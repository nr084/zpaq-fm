#pragma once

#include <string>
#include <iosfwd>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace zfm::console {

// Flush once after composing a complete GUI update.
std::ostream& paint();

inline int menuStep(int current,int count,int direction){
    if(count<=0)return -1;
    return direction<0 ? (current==0?count-1:current-1)
                       : (current+1==count?0:current+1);
}

template<class Skip>
int menuStep(int current,int count,int direction,Skip skip){
    for(int n=0;n<count;++n){
        current=menuStep(current,count,direction);
        if(!skip(current))return current;
    }
    return -1;
}

// Shared key codes used by the manager and all modal dialogs.
constexpr int unicodeBase = 0x400000;
constexpr int keyF1 = 1059;
constexpr int keyF10 = 1068;
constexpr int keyUp = 1072;
constexpr int keyDown = 1080;
constexpr int keyLeft = 1075;
constexpr int keyRight = 1077;
constexpr int keyPageUp = 1073;
constexpr int keyPageDown = 1081;
constexpr int keyHome = 1071;
constexpr int keyEnd = 1079;
constexpr int keyAltF1 = 4001;
constexpr int keyAltF2 = 4002;
constexpr int keyInsert = 4003;
constexpr int keyShiftUp = 4004;
constexpr int keyShiftDown = 4005;
constexpr int keyAltH = 4006;
constexpr int keyAltV = 4007;
constexpr int keyResize = 3000000;
constexpr int keyMouse = 2000000;

// Keep wheel reports separate from clicks, keyboard codes and Unicode.
// Wheel events are routed only by the desktop, never through menu hit testing.
struct WheelEvent {
    int x, y, steps; // one-based viewport coordinates, positive toward the bottom
    static constexpr int flag = 1 << 30;
    static bool isWheel(int code) { return code >= flag; }
    int encode() const {
        if(x<1 || x>4095 || y<1 || y>4095 || !steps)return 0;
        const int magnitude=steps>31 || steps< -31 ? 31 : (steps<0 ? -steps : steps);
        return flag | ((steps<0 ? 32 : 0) | magnitude)<<24 | (y<<12) | x;
    }
    static WheelEvent decode(int code) {
        return {code&4095,(code>>12)&4095,((code>>24)&31)*((code&(1<<29))?-1:1)};
    }
};

std::pair<int, int> terminalSize();
void initialize();
void restore();
void clear(const std::string& background);
void pause(const std::string& message);
struct HelpTopic { char shortcut; std::string title,text; };
void showHelp(const std::vector<HelpTopic>& topics,bool russian,const std::string& background,
              const std::function<void()>& redraw);

struct AboutInfo {
    std::string title, product, copyright, engines, build, close;
    std::string classic, franz, platform, compiler, timestamp;
};
void aboutDialog(const AboutInfo& info);

void message(const std::string& title, const std::string& text,
             const std::string& background, bool error = false);
enum class CheckState {List,Reading,Progress,Match,Mismatch,Missing,Error,Invalid};
struct CheckEvent {
    CheckState state;
    std::string name,algorithm,expected,actual;
    std::uint64_t bytes=0,total=0;
};
using CheckSink=std::function<bool(const CheckEvent&)>;
using CheckJob=std::function<void(const CheckSink&)>;
void checksumMonitor(const std::string& request,bool ru,const CheckJob& job);
void viewer(const std::string& title, const std::string& text,
            const std::string& background);
// The progress renderer owns the display until withActivity joins its worker.
void setProgressDesktop(std::function<void(int,int)> redraw);
enum class CancelPrompt { None, Copy, Extract };
// Draw a non-blocking modal progress surface. Callers update it between items.
bool progress(const std::string& title, const std::string& detail,
              size_t current, size_t total, const std::string& background,
              const std::string& cancelText,bool animated,bool ru=false,
              CancelPrompt prompt=CancelPrompt::None);
// Keep the operation on the calling thread. Only the spinner writes to the
// terminal until the operation returns or throws.
using ProgressCallback=std::function<bool(std::uint64_t,std::uint64_t)>;
bool withActivity(const std::function<bool(const ProgressCallback&)>& operation,bool& cancelled);
int readKey();
int idleKey(int timeoutMs = 150);
void testKeys();
bool lastDialogCancelled();
std::uint64_t modalEpoch();
std::string input(const std::string& title,
                  const std::string& prompt,
                  const std::string& background,
                  const std::string& initial = {});
struct FormResult { bool accepted{}; std::string value, secondValue; };
FormResult form(const std::string& title, const std::string& prompt,
                const std::string& background, const std::string& initial = {},
                const std::vector<std::string>& buttons = {"OK", "Cancel"},
                const std::string& secondPrompt = {}, const std::string& secondInitial = {}, bool secret=false);
struct DescribedItem { std::string label, description; };
int describedSelect(const std::string& title,const std::string& subtitle,
                    const std::vector<DescribedItem>& items,int initial,
                    const std::function<void()>& redraw);

struct ChecksumChoice {
    int algorithm=-1;
    bool perFile=false, perDirectory=false, unixFormat=false;
};
ChecksumChoice checksumDialog(const std::vector<std::string>& algorithms,
                              ChecksumChoice initial, bool russian,
                              const std::function<void()>& redraw);
struct SortChoice { int index; bool reverse; };
SortChoice sortDialog(const std::string& title, const std::vector<std::string>& choices,
                      const std::string& reverseLabel, const std::string& cancelLabel,
                      SortChoice initial);

int horizontalPair(const std::string& title, const std::string& left,
                   const std::string& right, int initial);

bool confirm(const std::string& title, const std::string& prompt,
             const std::string& yes, const std::string& no);

int select(const std::string& title, const std::vector<std::string>& items,
           const std::string& background, int initial = 0,
           const std::vector<bool>& disabled = {}, bool error = false,
           bool forceVertical = false, int hintRGB = -1,
           const std::function<void()>& redraw = {});

} // namespace zfm::console
