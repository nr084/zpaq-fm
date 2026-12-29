#pragma once
#include "console_gui.h"
#include <string_view>

namespace zfm::console {

// A byte source accepts a timeout in ms (-1 = blocking), returning -1 on
// timeout. Keep lookahead here so progress polling and dialogs share it.
class TerminalInput {
    int pending = -1;
    bool vt52;
    int escapeWait;
    int continuationWait;

    static int decode(std::string_view args, int final, bool ss3) {
        // PuTTY SCO uses bare CSI M..V. xterm sends SS3 P..S or
        // parameterized CSI 1;modifier P..S instead.
        if (!ss3 && args.empty() && final >= 'M' && final <= 'V')
            return keyF1 + final - 'M';
        if (args == "[" && final >= 'A' && final <= 'E')
            return keyF1 + final - 'A'; // Linux virtual console
        const bool mouse = !args.empty() && args.front() == '<';
        if (mouse) args.remove_prefix(1);
        int values[3]{}, index = 0;
        for (char c : args) {
            if (c == ';' && index < 2) { ++index; continue; }
            if (c < '0' || c > '9' || values[index] > 99999) return 0;
            values[index] = values[index] * 10 + c - '0';
        }
        const int n = values[0], mod = values[1];
        if (mouse) {
            const int x = values[1], y = values[2];
            if (index != 2 || final != 'M') return 0;
            if (n == 64 || n == 65) return WheelEvent{x,y,n==64?-1:1}.encode();
            if (n || x < 1 || x > 4095 || y < 1 || y > 243)
                return 0;
            return keyMouse + (y << 12) + x;
        }
        if (index > 1) return 0;
        if (ss3 && args.empty() && final == 'M') return 13;
        if (final == 'Z' && args.empty()) return 9;
        if (mod == 3 && (final == 'P' || (final == '~' && n == 11))) return keyAltF1;
        if (mod == 3 && (final == 'Q' || (final == '~' && n == 12))) return keyAltF2;
        if (final == 'A') return mod == 2 ? keyShiftUp : keyUp;
        if (final == 'B') return mod == 2 ? keyShiftDown : keyDown;
        if (final == 'C') return keyRight;
        if (final == 'D') return keyLeft;
        if (final == 'H') return keyHome;
        if (final == 'F') return keyEnd;
        if (final >= 'P' && !index && final <= (ss3 ? 'Y' : 'S') && n <= 1)
            return keyF1 + final - 'P';
        if (final != '~' || index) return 0;
        if (n == 1 || n == 7) return keyHome;
        if (n == 4 || n == 8) return keyEnd;
        if (n == 2) return keyInsert;
        if (n == 5 || n == 6) return n == 5 ? keyPageUp : keyPageDown;
        if (n >= 11 && n <= 15) return keyF1 + n - 11;
        if (n >= 17 && n <= 21) return keyF1 + 5 + n - 17;
        return 0;
    }

public:
    explicit TerminalInput(bool remote=false, bool legacyVT52=false)
        : vt52(legacyVT52), escapeWait(remote ? 180 : 40), continuationWait(remote ? 350 : 80) {}

    bool buffered() const { return pending >= 0; }

    template<class Read>
    int next(Read read) {
        int c = buffered() ? std::exchange(pending, -1) : read(-1);
        if (c == 27 || c == 0x9b || c == 0x8f) {
            int prefix = c == 27 ? read(escapeWait) : c == 0x9b ? '[' : 'O';
            if (vt52 && prefix >= 'P' && prefix <= 'Y') return keyF1 + prefix - 'P'; // VT52
            if(c==27 && (prefix=='h' || prefix=='H'))return keyAltH;
            if(c==27 && (prefix=='v' || prefix=='V'))return keyAltV;
            if (prefix != '[' && prefix != 'O') {
                pending = prefix;
                return 27;
            }
            // Once CSI/SS3 starts, a truncated or unsupported sequence
            // must never become a Cancel event.
            char args[32];
            for (size_t i = 0; i < sizeof args; ++i) {
                int d = read(continuationWait);
                if (d < 32 || d > 126) { pending = d; return 0; }
                if (d >= 64 && !(i == 0 && prefix == '[' && d == '['))
                    return decode({args, i}, d, prefix == 'O');
                args[i] = static_cast<char>(d);
            }
            return 0;
        }
        if (c == 3) return 27; // Ctrl+C cancels the active dialog.
        if (c == 10) return 13;
        if (c == 127) return 8;
        if (c < 128) return c;
        if (c < 0xc2 || c > 0xf4) return 0;
        const int count = c < 224 ? 1 : c < 240 ? 2 : 3;
        int cp = c & (127 >> (count + 1));
        for (int i = 0; i < count; ++i) {
            int d = read(continuationWait);
            if ((d & 0xc0) != 0x80) { pending = d; return 0; }
            cp = (cp << 6) | (d & 63);
        }
        if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return 0;
        return unicodeBase + cp;
    }
};
}
