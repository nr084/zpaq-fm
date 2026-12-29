#include "console_gui.h"
#include "screen_buffer.h"
#include "transfer_rate.h"

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <future>
#include <atomic>
#include <sstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <conio.h>
#  include <windows.h>
#else
#  include <termios.h>
#  include <stdexcept>
#  include <unistd.h>
#  include <sys/ioctl.h>
#  include <poll.h>
#  include <cerrno>
#  include "terminal_input.h"
#endif

namespace zfm::console {

static std::uint64_t modalEpochValue=0;
std::uint64_t modalEpoch(){return modalEpochValue;}
static bool cancelled = false;
static void beginModal(){++modalEpochValue;}

#ifdef _WIN32
static HANDLE inputHandle = INVALID_HANDLE_VALUE;
static void syncScreenBuffer(){
    HANDLE out=GetStdHandle(STD_OUTPUT_HANDLE); CONSOLE_SCREEN_BUFFER_INFO info{};
    if(out==INVALID_HANDLE_VALUE||!GetConsoleScreenBufferInfo(out,&info))return;
    SHORT cols=(SHORT)(info.srWindow.Right-info.srWindow.Left+1);
    SHORT rows=(SHORT)(info.srWindow.Bottom-info.srWindow.Top+1);
    if(cols>0&&rows>0&&(info.dwSize.X!=cols||info.dwSize.Y!=rows)){
        COORD size{cols,rows}; SetConsoleScreenBufferSize(out,size);
    }
}
static DWORD oldInputMode = 0,activeInputMode=0;
static bool inputChanged = false;
#else
static bool posixMouse = false;
static termios posixOld{},posixActive{};
static bool posixRaw = false;
static TerminalInput terminalInput;

static bool ready(int timeout) {
    pollfd fd{STDIN_FILENO, POLLIN, 0};
    int result;
    do { result = ::poll(&fd, 1, timeout); } while (result < 0 && errno == EINTR);
    return result != 0;
}

static int readByte(int timeout) {
    unsigned char byte;
    for (;;) {
        if (timeout >= 0 && !ready(timeout)) return -1;
        const auto count = ::read(STDIN_FILENO, &byte, 1);
        if (count == 1) return byte;
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (timeout >= 0) return -1;
            ready(-1);
            continue;
        }
        if (timeout >= 0) return -1;
        restore();
        std::exit(count == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }
}
#endif

std::pair<int, int> terminalSize() {
#ifdef _WIN32
    syncScreenBuffer();
    CONSOLE_SCREEN_BUFFER_INFO info{};
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(out, &info)) {
        return {std::max(40, static_cast<int>(info.srWindow.Right - info.srWindow.Left + 1)),
                std::max(16, static_cast<int>(info.srWindow.Bottom - info.srWindow.Top + 1))};
    }
#else
    winsize size{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col && size.ws_row)
        return {std::max(40, static_cast<int>(size.ws_col)),
                std::max(16, static_cast<int>(size.ws_row))};
#endif
    return {120, 30};
}

static ScreenBuffer& screen(){
    static ScreenBuffer buffer(std::cout,terminalSize);
    return buffer;
}
std::ostream& paint(){
    static std::ostream stream(&screen());
    return stream;
}

void initialize() {
    screen().invalidate();
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &mode))
        SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    std::cout<<"\x1b[?25l"<<std::flush;
    inputHandle = GetStdHandle(STD_INPUT_HANDLE);
    if (inputHandle != INVALID_HANDLE_VALUE && GetConsoleMode(inputHandle, &oldInputMode)) {
        DWORD next = (oldInputMode | ENABLE_EXTENDED_FLAGS | ENABLE_MOUSE_INPUT |
                      ENABLE_WINDOW_INPUT) & ~(ENABLE_QUICK_EDIT_MODE | ENABLE_LINE_INPUT |
                                               ENABLE_ECHO_INPUT);
        if (SetConsoleMode(inputHandle, next)){inputChanged=true;activeInputMode=next;}
    }
#else
    terminalInput = TerminalInput(std::getenv("SSH_TTY") || std::getenv("SSH_CONNECTION") ||
                                  std::getenv("SSH_CLIENT"), std::getenv("TERM") && std::string_view(std::getenv("TERM"))=="vt52");
    if (tcgetattr(STDIN_FILENO, &posixOld) != 0)
        throw std::runtime_error("Interactive terminal required. For SSH use ssh -t host zfm");
    {
        posixActive=posixOld;
        auto& raw=posixActive;
        // Handle control keys in the UI. Do not let Ctrl+S stop output or
        // Ctrl+C, Ctrl+\ and Ctrl+Z terminate/suspend the terminal session.
        raw.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
        raw.c_iflag &= ~(IXON | IXOFF | ISTRIP | IGNCR | INLCR);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
            throw std::runtime_error("Cannot configure the terminal keyboard");
        posixRaw = true;
    }
    std::cout << "\x1b[?25l\x1b[?1000h\x1b[?1006h" << std::flush;
    posixMouse = true;
#endif
}

void restore() {
    std::cout.clear();
    paint().clear();
#ifdef _WIN32
    if(inputChanged)std::cout<<"\x1b[?2026l\x1b[0m\x1b[2J\x1b[H\x1b[?25h"<<std::flush;
    if (inputChanged && inputHandle != INVALID_HANDLE_VALUE)
        SetConsoleMode(inputHandle, oldInputMode);
#else
    if(posixRaw)tcsetattr(STDIN_FILENO,TCSANOW,&posixOld);
    if(posixMouse)std::cout<<"\x1b[?2026l\x1b[?1000l\x1b[?1006l\x1b[0m\x1b[2J\x1b[H\x1b[?25h"<<std::flush;
    posixRaw=posixMouse=false;
#endif
}

void clear(const std::string& background) {
    screen().invalidate();
    std::cout << background << "\x1b[2J\x1b[H" << std::flush;
}

void pause(const std::string& message) {
    screen().invalidate();
    beginModal();
    std::cout << "\n" << message << "\nPress any key..." << std::flush;
    while (readKey() == keyResize) {}
}

static std::string rule(int columns){
    std::string out;
    while(columns-->0)out+="─";
    return out;
}
static std::string trimWidth(const std::string&, size_t, bool);
static std::string pad(const std::string&, size_t);
static std::string borderStyle(const std::string&);
static size_t textWidth(const std::string&);
static constexpr const char* dialogBackground = "\x1b[47;30m";

// The two corners, two spaces and at least one rule on each side are reserved.
// For odd free widths the extra cell belongs to the right rule.
static std::string framedHeading(int width,const std::string& title,const std::string& fill,
                                 bool error,const char* left,const char* right){
    const int limit=std::max(1,width-6);
    auto label=title;
    if(textWidth(label)>size_t(limit))
        label=trimWidth(label,limit-1,false)+"…";
    if(!label.empty())label=" "+label+" ";
    const int free=width-2-int(textWidth(label));
    const auto frame="\x1b[0m"+fill+(error?"\x1b[1;97m":"\x1b[90m");
    return frame+left+rule(free/2)+(error?"\x1b[97m":"\x1b[34m")
           +label+frame+rule(free-free/2)+right+"\x1b[0m";
}

static std::string dialogHeading(int width,const std::string& title,
                                 const std::string& fill=dialogBackground,
                                 bool error=false,bool divider=false){
    return framedHeading(width,title,fill,error,divider?"├":"┌",divider?"┤":"┐");
}

void message(const std::string& title, const std::string& text,
             const std::string& background, bool error) {
    beginModal();
    do {
        auto size = terminalSize();
        int width = std::max(40, size.first), height = std::max(16, size.second);
        size_t maxContent=textWidth(title)+2;
        size_t start=0;
        while(start<=text.size()){
            size_t end=text.find('\n',start); if(end==std::string::npos)end=text.size();
            maxContent=std::max(maxContent,textWidth(text.substr(start,end-start)));
            if(end==text.size())break; start=end+1;
        }
        int boxWidth = std::min(width - 4, std::max(30, std::min(72, static_cast<int>(maxContent)+4)));
        std::vector<std::string> lines;
        std::string line;
        int columns=0;
        for (unsigned char c : text) {
            bool lead=(c&192)!=128;
            if(c=='\n'||(lead&&columns>=boxWidth-4)){lines.push_back(line);line.clear();columns=0;}
            if(lead&&c!='\n')++columns;
            if (c != '\n') line.push_back(c);
        }
        if (!line.empty() || lines.empty()) lines.push_back(line);
        int boxHeight = std::min(height - 2, static_cast<int>(lines.size()) + 2);
        int x = (width - boxWidth) / 2 + 1, y = std::max(1, (height - boxHeight) / 2);
        std::string fill = error ? "\x1b[41;97m" : dialogBackground;
        std::string border = error ? "\x1b[1;97m" : borderStyle(background);
        auto at = [](int row, int col) { return "\x1b[" + std::to_string(row) + ";" + std::to_string(col) + "H"; };
        paint()<<at(y,x)<<dialogHeading(boxWidth,title,fill,error);
        for(int i=0;i<boxHeight-2;++i)
            paint()<<at(y+1+i,x)<<fill<<border<<"│ "<<fill<<pad(lines[i],boxWidth-4)<<border<<" │";
        paint()<<at(y+boxHeight-1,x)<<fill<<border<<"└"<<rule(boxWidth-2)<<"┘\x1b[0m"<<std::flush;
    } while(readKey()==keyResize);
}

static int readEvent(int timeout=-1);
namespace { static std::string volume(std::uint64_t); }
void checksumMonitor(const std::string &request, bool ru, const CheckJob &job) {
    beginModal();
    using S = CheckState;
    struct Line {
        std::string status, text, type;
        int color;
    };
    std::vector<Line> lines;
    std::vector<size_t> problems;
    std::mutex lock;
    std::vector<CheckEvent> pending;
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> bytes{0}, work{0};
    bool started = false, finished = false, filtered = false, follow = true;
    std::string current, algorithm, types;
    std::vector<std::string> algorithms;
    size_t planned = 0, invalid = 0, oversized = 0;
    size_t top = 0, ok = 0, bad = 0, missing = 0, errors = 0, lists = 0, offset = 0;
    uint64_t size = 0;
    unsigned frame = 0;
    TransferRate rate;
    auto safe = [](std::string s) {
        for (char &c : s)
            if ((unsigned char)c < 32 || c == 127)
                c = ' ';
        return s;
    };
    auto append = [&](std::string status, std::string text, int color, bool issue, std::string type = {}) {
        if (issue)
            problems.push_back(lines.size());
        lines.push_back({std::move(status), safe(std::move(text)), std::move(type), color});
    };
    auto receive = [&](const CheckEvent &e) {
        if (e.state != S::Invalid && !e.algorithm.empty() &&
            std::find(algorithms.begin(), algorithms.end(), e.algorithm) == algorithms.end()) {
            algorithms.push_back(e.algorithm);
            if (!types.empty()) types += ", ";
            types += e.algorithm;
        }
        switch (e.state) {
        case S::List:
            planned = e.total;
            ++lists;
            append("#" + std::to_string(lists), e.name, 96, false);
            break;
        case S::Reading:
            current = safe(e.name);
            algorithm = e.algorithm;
            size = e.total;
            break;
        case S::Match:
            ++ok;
            append("OK", e.name, 92, false, e.algorithm);
            break;
        case S::Mismatch:
            ++bad;
            append("BAD", e.name, 91, true, e.algorithm);
            append(ru ? "Список" : "Expected", e.expected, 93, true);
            append(ru ? "Файл" : "Actual", e.actual, 93, true);
            break;
        case S::Missing:
            ++missing;
            append("MISSING", e.name, 93, true, e.algorithm);
            break;
        case S::Invalid:
            if (e.algorithm.empty()) {
                ++invalid;
                append("SKIP", (ru ? "Нет контрольных сумм · " : "No checksums · ") + e.name, 93, true);
            } else {
                ++oversized;
                append("SKIP", (ru ? "Больше 2 МиБ · " : "Over 2 MiB · ") + e.name, 93, true);
            }
            break;
        case S::Error:
            ++errors;
            append("ERROR", e.name, 91, true, e.algorithm);
            break;
        default:
            break;
        }
        if (e.state != S::Reading)
            current.clear();
    };
    auto sink = [&](const CheckEvent &e) {
        if (stop)
            return false;
        if (e.state == S::Progress) {
            if (e.total) {
                auto old = bytes.exchange(e.bytes);
                if (old <= e.bytes)
                    work += e.bytes - old;
            }
            return true;
        }
        if (e.state == S::Reading)
            bytes = 0;
        std::lock_guard<std::mutex> guard(lock);
        pending.push_back(e);
        return true;
    };
    std::future<void> worker;
    struct StopOnExit {
        std::atomic<bool> &flag;
        ~StopOnExit() { flag = true; }
    } guard{stop};
    for (;;) {
        if (started && !finished &&
            worker.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            try {
                worker.get();
            } catch (const std::exception &e) {
                sink({S::Error, e.what()});
            }
            finished = true;
        }
        std::vector<CheckEvent> updates;
        {
            std::lock_guard<std::mutex> guard(lock);
            updates.swap(pending);
        }
        for (auto &e : updates)
            receive(e);
        if (finished)
            current.clear();
        const auto [width, height] = terminalSize();
        const int w = width - 2, h = height - 2, inner = w - 4;
        const bool compact = inner < 82;
        const int first = compact ? 8 : 6;
        const size_t page = std::max(1, h - first - 4);
        const auto active = !finished && !filtered && !current.empty();
        const size_t count = filtered ? problems.size() : lines.size() + active;
        const size_t last = count > page ? count - page : 0;
        top = follow ? last : std::min(top, last);
        auto at = [](int row) { return "\x1b[" + std::to_string(row + 2) + ";2H"; };
        auto style = [](int fg) { return "\x1b[0;40;" + std::to_string(fg) + "m"; };
        const auto border = style(96);
        auto row = [&](int y, std::string tag, std::string text, int color) {
            paint() << at(y) << border << "│ " << style(color) << tag
                    << pad(trimWidth(text, inner - textWidth(tag), false), inner - textWidth(tag)) << border
                    << " │";
        };
        auto divider = [&](int y) { paint() << at(y) << border << "├" << rule(w - 2) << "┤"; };
        const auto title = ru ? "Проверка контрольных сумм" : "Checksum verification";
        const std::string label = " " + std::string(title) + " ";
        const int left = (w - 2 - int(textWidth(label))) / 2;
        paint() << at(0) << border << "┌" << rule(left) << style(97) << label << border
                << rule(w - 2 - left - textWidth(label)) << "┐";
        const auto total = std::max(planned, lists);
        const auto checked = ok + bad;
        const auto skipped = invalid + oversized + missing + errors;
        const auto number = [](size_t n) { return std::to_string(n); };
        const auto scope = (ru ? "Списков: " : "Lists: ") +
            (total ? number(lists) + "/" + number(total) : finished ? "0" : "…") +
            (request.empty() ? "" : "  ·  " + safe(request));
        row(1, "", scope, 97);
        row(2, "", (ru ? "Тип: " : "Type: ") + (types.empty() ? std::string("—") : types), 96);
        const auto verified = (ru ? "Проверено: " : "Checked: ") + number(checked) +
                              (ru ? "   Успешно: " : "   Passed: ") + number(ok);
        const auto failed = (ru ? "Не совпало: " : "Mismatched: ") + number(bad);
        const auto omitted = (ru ? "Не проверено: " : "Not checked: ") + number(skipped);
        row(3, "", verified + (compact ? "" : "   " + failed), bad ? 91 : checked ? 92 : 97);
        if (compact) row(4, "", failed + "  " + omitted, bad ? 91 : skipped ? 93 : 97);
        const auto noSums = (ru ? "Без сумм: " : "No sums: ") + number(invalid) +
                            (ru ? "  >2 МиБ: " : "  >2 MiB: ") + number(oversized);
        const auto issues = (ru ? "Нет файла: " : "Missing: ") + number(missing) +
                            (ru ? "  Ошибки: " : "  Errors: ") + number(errors);
        if (compact) {
            row(5, "", noSums, invalid || oversized ? 93 : 37);
            row(6, "", issues, missing || errors ? 93 : 37);
        } else {
            row(4, "", omitted + "   " + noSums + "   " + issues, skipped ? 93 : 37);
        }
        divider(first - 1);
        auto tag = [](const std::string &status, const std::string &type) {
            return pad(status, 9) + (type.empty() ? "" : pad(type, 10));
        };
        for (size_t i = 0; i < page; ++i) {
            if (active && top + i == lines.size()) {
                const auto percent = size ? int(100.0 * std::min(bytes.load(), size) / size) : 0;
                row(first + i, tag(std::string(1, "|/-\\"[frame % 4]) + " " + std::to_string(percent) + "%", algorithm),
                    current, frame % 2 ? 96 : 92);
                continue;
            }
            if (top + i >= count) {
                row(first + i, "", "", 37);
                continue;
            }
            const auto &item = lines[filtered ? problems[top + i] : top + i];
            const auto prefix = tag(item.status, item.type);
            const size_t available = inner - textWidth(prefix);
            auto text = item.text;
            if (offset && textWidth(text) > available) {
                const auto skip = std::min(offset, textWidth(text) - available + 1);
                size_t start = 0;
                for (size_t j = 0; j < skip; ++j) {
                    ++start;
                    while (start < text.size() && (text[start] & 0xc0) == 0x80)
                        ++start;
                }
                text = "…" + text.substr(start);
            }
            row(first + i, prefix, text, item.color);
        }
        divider(h - 4);
        const std::string spin(1, "|/-\\"[frame++ % 4]);
        if (finished) {
            const auto result = stop ? (ru ? "Остановлено" : "Stopped")
                : bad || skipped ? (ru ? "Завершено с замечаниями" : "Completed with issues")
                : (ru ? "Проверка завершена" : "Verification complete");
            row(h - 3, "", result, stop || bad || skipped ? 93 : 92);
        } else {
            const auto n = std::min(size, bytes.load());
            const int percent = size ? int(100.0 * n / size) : 0;
            const std::string tail =
                current.empty() ? ""
                                : std::to_string(percent) + "%  " + speedText(rate.sample(work.load()), ru);
            const auto available = inner - 3 - int(textWidth(tail));
            const auto item = current.empty() ? (ru ? "Чтение списка…" : "Reading list…")
                                              : algorithm + "  " + volume(n) + " / " + volume(size);
            row(h - 3, spin + " ", pad(trimWidth(item, available, false), available) + " " + tail,
                frame % 2 ? 96 : 92);
        }
        row(h - 2, "",
            filtered
                ? (ru ? "F2 Все   ↑↓ PgUp PgDn   Esc Выход" : "F2 All   ↑↓ PgUp PgDn   Esc Close")
                : (finished
                       ? (ru ? "F2 Ошибки  ↑↓ PgUp PgDn  Esc Выход" : "F2 Issues  ↑↓ PgUp PgDn  Esc Close")
                       : (ru ? "F2 Ошибки  ↑↓ PgUp PgDn  Esc Стоп" : "F2 Issues  ↑↓ PgUp PgDn  Esc Stop")),
            96);
        paint() << at(h - 1) << border << "└" << rule(w - 2) << "┘\x1b[0m" << std::flush;
        if (!started) {
            worker = std::async(std::launch::async, [&] { job(sink); });
            started = true;
        }
        const int k = finished ? readKey() : readEvent(90);
        const bool click = k >= keyMouse && k < keyResize && ((k - keyMouse) >> 12) == h;
        if (k == 27 || k == keyF10 || (click && ((k - keyMouse) & 4095) > 22)) {
            if (finished)
                return;
            stop = true;
        } else if (k == 13 && finished)
            return;
        else if(k==1060 || k=='2' || click){filtered=!filtered;follow=false;top=0;}
        else if(k==keyRight)offset=std::min<size_t>(offset+16,131072);
        else if(k==keyLeft)offset=offset>16?offset-16:0;
        else if(k==keyHome){top=0;follow=false;offset=0;}
        else if(k==keyEnd)follow=true;
        else if(k==keyPageUp || k==keyUp){size_t n=k==keyPageUp?page:1;top=top>n?top-n:0;follow=false;}
        else if(k==keyPageDown || k==keyDown){top=std::min(last,top+(k==keyPageDown?page:1));follow=top==last;}
    }
}

void viewer(const std::string& title, const std::string& text,
            const std::string& background) {
    beginModal();
    std::vector<std::string> lines; std::string line;
    for(unsigned char c:text){
        if(c=='\n'){lines.push_back(line);line.clear();}
        else if(c=='\r'){}
        else if(c=='\t')line+="    ";
        else if(c<32 || c==127)line+='.';
        else line.push_back(static_cast<char>(c));
    }
    if(!line.empty()||lines.empty())lines.push_back(line);
    size_t top=0;
    std::string encoding="UTF-8";
    for(;;){
        auto s=terminalSize(); int w=std::max(40,s.first),h=std::max(16,s.second); int rows=h-2;
        auto at=[](int row,int col){return "\x1b["+std::to_string(row)+";"+std::to_string(col)+"H";};
        const std::string body="\x1b[44;97m";

        size_t firstLine=lines.empty()?0:top+1, lastLine=lines.empty()?0:std::min(lines.size(),top+(size_t)rows);
        int percent=lines.empty()?100:(int)(((lastLine?lastLine:1)*100)/lines.size()); if(percent>100)percent=100;
        std::string header=title+"  ["+std::to_string(firstLine)+"-"+std::to_string(lastLine)+"/"+std::to_string(lines.size())+"]  "+std::to_string(percent)+"%";
        paint()<<at(1,1)<<framedHeading(w,header,dialogBackground,false,"*","*");
        for(int r=0;r<rows;++r){size_t i=top+(size_t)r;std::string row=i<lines.size()?lines[i]:"";std::string rowStyle="\x1b[97m";if(row.rfind("OK",0)==0)rowStyle="\x1b[92m";else if(row.rfind("BAD",0)==0||row.rfind("MISSING",0)==0||row.rfind("ERROR",0)==0)rowStyle="\x1b[91m";paint()<<at(r+2,1)<<body<<rowStyle<<pad(trimWidth(row,w,false),w)<<"\x1b[0m";}
        const std::vector<std::string> buttons={"1 Помощь","2 Перейти","3 Начало","4 Конец","8 Кодировка","0 Выход"};
        paint()<<at(h,1); const int separators=(int)buttons.size()-1,usable=std::max(1,w-separators),base=usable/(int)buttons.size(),extra=usable%(int)buttons.size();
        for(size_t i=0;i<buttons.size();++i){int cw=base+(i<(size_t)extra?1:0);std::string b=trimWidth(buttons[i],(size_t)cw,false);paint()<<"\x1b[46;30m\x1b[33m"<<(b.empty()?"":b.substr(0,1))<<"\x1b[30m"<<pad(b.size()>1?b.substr(1):"",(size_t)std::max(0,cw-(int)std::min<size_t>(1,b.size())));if(i+1<buttons.size())paint()<<"\x1b[40;37m ";}
        paint()<<"\x1b[0m"<<std::flush;
        int c=readKey(); if(c==27||c==1068){return;} if(c==1060){std::string value=input("Перейти к строке","Номер строки",background,std::to_string(top+1));try{size_t lineNo=std::stoull(value);if(lineNo>0)top=std::min(lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0,lineNo-1);}catch(...){}} else if(c==1066){const std::vector<std::string> encodings={"UTF-8","Windows-1251","OEM 866","ASCII"};int n=select("Кодировка",encodings,background,encoding=="UTF-8"?0:encoding=="Windows-1251"?1:encoding=="OEM 866"?2:3);if(n>=0)encoding=encodings[(size_t)n];} else if(c==1061)top=0; else if(c==1062)top=lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0; else if(c==keyUp&&top) --top; else if(c==keyDown&&top+(size_t)rows<lines.size())++top; else if(c==keyHome)top=0; else if(c==keyEnd)top=lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0; else if(c==1000+73)top=top>static_cast<size_t>(rows)?top-rows:0; else if(c==1000+81)top=std::min(lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0,top+(size_t)rows);
    }
}

static int selectTwo(const std::string&,const std::vector<std::string>&,
                     const std::string&,int,bool,const std::string&);
namespace {
struct ProgressBox {
    int width, x, y;
    static ProgressBox layout(std::pair<int,int> size){
        const int cols=std::max(40,size.first),rows=std::max(16,size.second);
        const int w=std::min(86,cols-4);
        return {w,(cols-w)/2+1,(rows-6)/2+1};
    }
};
thread_local int cancelWidth=0;
struct ProgressView {
    std::string title,detail,background,cancelText;
    size_t current=0,total=0;
    bool animated=false,ru=false;
    std::pair<int,int> size{};
};
thread_local ProgressView currentView;
thread_local CancelPrompt cancelPrompt=CancelPrompt::None;
thread_local std::function<void(int,int)> desktop;
static void drawProgress(const ProgressView&,const ProgressBox&);
constexpr int speedWidth=12;
constexpr char spinner[]="|/-\\";

static std::string volume(std::uint64_t bytes){
    static constexpr const char* units[]={"B","KiB","MiB","GiB","TiB","PiB","EiB"};
    double value=double(bytes);
    int unit=0;
    while(value>=1024 && unit<6){value/=1024;++unit;}
    char buf[32];
    std::snprintf(buf,sizeof buf,unit?"%.1f %s":"%.0f %s",value,units[unit]);
    return buf;
}

class Activity {
    std::uint64_t processed=0,expected=0;
    std::mutex lock;
    std::condition_variable wake;
    bool stopped=false;
    std::thread worker;
public:
    void report(std::uint64_t done,std::uint64_t total){
        if(!total)return;
        std::lock_guard<std::mutex> guard(lock);
        processed=std::min(done,total);
        expected=total;
    }
    // The operation may ask a question while the animation thread owns the screen.
    std::mutex display;
    bool resetProgress=false, dismissed=false;
    Activity(){
        const int button=cancelWidth;
        try {
            worker=std::thread([this,button,view=currentView,redraw=desktop]() mutable {
                try{
                using Clock=std::chrono::steady_clock;
                auto repaintAt=Clock::now()+std::chrono::minutes(1);
                auto box=ProgressBox::layout(view.size);
                const bool ru=view.ru;
                TransferRate rate;
                std::uint64_t baseline=0;
                std::unique_lock<std::mutex> guard(lock);
                unsigned frame=0; int previous=-1;
                while(!wake.wait_for(guard,std::chrono::milliseconds(125),[this]{return stopped;})){
                    const auto done=processed,total=expected;
                    guard.unlock();
                    std::lock_guard<std::mutex> painting(display);
                    if(dismissed)return;
                    if(resetProgress){
                        previous=-1;
                        rate=TransferRate();
                        baseline=done;
                        resetProgress=false;
                    }
                    const auto size=terminalSize();
                    if(size!=view.size || Clock::now()>=repaintAt){
                        view.size=size;
                        box=ProgressBox::layout(size);
                        screen().invalidate();
                        if(redraw)redraw(size.first,size.second);
                        drawProgress(view,box);
                        previous=-1;
                        repaintAt=Clock::now()+std::chrono::minutes(1);
                    }
                    std::string update="\x1b["+std::to_string(box.y+1)+";"+std::to_string(box.x+2)+"H\x1b[47;1;34m"+spinner[++frame%4];
                    const int value=total?(done==total?100:std::min(99,int(100.0*done/total))):-1;
                    if(total){
                        const auto speed=speedText(rate.sample(done-std::min(done,baseline)),ru);
                        const int spaces=std::max(0,speedWidth-int(textWidth(speed)));
                        update+="\x1b["+std::to_string(box.y+1)+";"+std::to_string(box.x+box.width-speedWidth-2)+"H\x1b[0;47;34m";
                        update+=std::string(spaces,' ')+speed;
                        const int room=(box.width-button)/2-3;
                        auto count=volume(done);
                        const auto both=count+" / "+volume(total);
                        if(int(both.size())<=room)count=both;
                        if(int(count.size())<=room){
                            update+="\x1b["+std::to_string(box.y+4)+";"+std::to_string(box.x+2)+"H\x1b[0;47;30m";
                            update+=pad(count,room);
                        }
                    }
                    if(value>=0 && value!=previous){
                        int width=box.width-4,fill=value*width/100;
                        update+="\x1b["+std::to_string(box.y+2)+";"+std::to_string(box.x+2)+"H\x1b[0;47;30m";
                        update+=std::string(fill,'#')+std::string(width-fill,' ');
                        update+="\x1b["+std::to_string(box.y+4)+";"+std::to_string(box.x+box.width-6)+"H";
                        update+=std::to_string(value)+"% ";
                        previous=value;
                    }
                    paint()<<update<<"\x1b[0m"<<std::flush;
                    guard.lock();
                }
                }catch(const std::exception&){ /* Rendering errors must not terminate the archive operation. */ }
            });
        } catch(const std::system_error&) {
            // A terminal decoration must not prevent extraction.
        }
    }
    ~Activity(){
        if(!worker.joinable())return;
        {std::lock_guard<std::mutex> guard(lock);stopped=true;}
        wake.notify_one();
        worker.join();
        // Recover the terminal after a long transfer or a disrupted SSH repaint.
        std::cout.clear();
        paint().clear();
        screen().invalidate();
#ifdef _WIN32
        if(inputChanged)SetConsoleMode(inputHandle,activeInputMode);
#else
        if(posixRaw){
            while(tcsetattr(STDIN_FILENO,TCSANOW,&posixActive)<0 && errno==EINTR){}
            tcflow(STDOUT_FILENO,TCOON);
        }
#endif
    }
};
}

static bool progressCancelled(Activity* activity);

bool withActivity(const std::function<bool(const ProgressCallback&)>& operation,bool& cancelled){

    Activity activity;
    cancelled=false;
    return operation([&](std::uint64_t done,std::uint64_t total){
        activity.report(done,total);
        cancelled=cancelled || progressCancelled(&activity);
        return cancelled;
    });
}

bool progress(const std::string& title, const std::string& detail,
              size_t current, size_t total, const std::string& background, const std::string& cancelText,bool animated,bool ru,CancelPrompt prompt) {
    beginModal();
    cancelPrompt=prompt;
    currentView={title,detail,background,cancelText,current,total,animated,ru,terminalSize()};
    cancelWidth=int(textWidth(cancelText))+4;
    drawProgress(currentView,ProgressBox::layout(currentView.size));
    paint()<<std::flush;
    return !progressCancelled(nullptr);
}

void setProgressDesktop(std::function<void(int,int)> redraw){desktop=std::move(redraw);}

namespace {
static void drawProgress(const ProgressView& view,const ProgressBox& box){
    const auto& [title,detail,background,cancelText,current,total,animated,ru,size]=view;
    const auto [boxWidth,x,y]=box;

    auto at=[](int row,int col){return "\x1b["+std::to_string(row)+";"+std::to_string(col)+"H";};
    const std::string line=borderStyle(background);
    const bool spin=animated && current<total;
    const int room=boxWidth-(spin?6+speedWidth+1:4);
    paint()<<at(y,x)<<dialogHeading(boxWidth,title)
           <<at(y+1,x)<<dialogBackground<<line<<"│ ";
    if(spin)paint()<<"\x1b[1;34m| ";
    paint()<<"\x1b[0;47;30m"<<pad(trimWidth(detail,room,false),spin?boxWidth-6:room)<<line<<" │";
    int inner=std::max(1,boxWidth-4); size_t safeTotal=total?total:1; size_t done=std::min(current,safeTotal);
    int filled=spin?0:(int)((done*inner)/safeTotal); if(filled>inner)filled=inner;
    std::string bar="["+std::string(filled,'#')+std::string(inner-filled,' ')+"]";
    paint()<<at(y+2,x)<<dialogBackground<<"\x1b[30m│"<<pad(bar,boxWidth-2)<<"│";
    paint()<<at(y+3,x)<<dialogBackground<<line<<"├"<<rule(boxWidth-2)<<"┤";
    std::string count=spin?"":std::to_string(current)+" / "+std::to_string(total);
    const std::string cancelLabel="< "+cancelText+" >";
    const int cancelWidth=static_cast<int>(textWidth(cancelLabel));
    int cancelX=x+(boxWidth-cancelWidth)/2;
    paint()<<at(y+4,x)<<dialogBackground<<"\x1b[30m│"<<pad(count,boxWidth-2)<<"│"
             <<at(y+4,cancelX)<<"\x1b[44;93m"<<cancelLabel<<"\x1b[0m"
             <<at(y+5,x)<<dialogBackground<<line<<"└"<<rule(boxWidth-2)<<"┘\x1b[0m";
}
}

static bool progressCancelled(Activity* activity){
    using Clock=std::chrono::steady_clock;
    static thread_local auto next=Clock::time_point{};
    const auto now=Clock::now();
    if(activity && now<next)return false;
    next=now+std::chrono::milliseconds(40);

    // Poll through the same decoder as other dialogs, including viewport-relative clicks.
    const int c=readEvent(0);
    bool requested=c==27 || c==keyF10 || (c==13 && cancelPrompt!=CancelPrompt::None);
    if(c>=keyMouse && c<keyResize){
        const auto box=ProgressBox::layout(terminalSize());
        const int x=(c-keyMouse)&4095,y=(c-keyMouse)>>12;
        const int left=box.x+(box.width-cancelWidth)/2;
        requested=y==box.y+4 && x>=left && x<left+cancelWidth;
    }
    if(!requested || cancelPrompt==CancelPrompt::None)return requested;

    std::unique_lock<std::mutex> surface;
    if(activity)surface=std::unique_lock<std::mutex>(activity->display);
    const bool ru=currentView.ru;
    const auto question=cancelPrompt==CancelPrompt::Copy
        ? (ru?"Прервать копирование?":"Stop copying?")
        : (ru?"Прервать распаковку?":"Stop extraction?");
    beginModal();
    const int answer=selectTwo(question,{ru?"Да":"Yes",ru?"Нет":"No"},{},1,true,
                               ru?"Отмена операции":"Cancel operation");
    cancelled=false; // Esc dismisses only this question.
    if(answer==0){
        if(activity)activity->dismissed=true;
        return true;
    }

    currentView.size=terminalSize();
    screen().invalidate();
    if(desktop)desktop(currentView.size.first,currentView.size.second);
    drawProgress(currentView,ProgressBox::layout(currentView.size));
    paint()<<std::flush;
    if(activity)activity->resetProgress=true;
    next=Clock::now()+std::chrono::milliseconds(40);
    return false;
}
// Text events cannot overlap legacy function-key codes or mouse coordinates.

static void appendInputChar(std::string& value, int c) {
    if (c>=unicodeBase && c<=unicodeBase+0x10ffff)c-=unicodeBase;
    else if(c<32 || c>=127)return;
    if (c < 128) value.push_back(static_cast<char>(c));
    else if (c < 0x800) {
        value.push_back(static_cast<char>(0xC0 | (c >> 6)));
        value.push_back(static_cast<char>(0x80 | (c & 63)));
    } else if (c < 0x10000) {
        value.push_back(static_cast<char>(0xE0 | (c >> 12)));
        value.push_back(static_cast<char>(0x80 | ((c >> 6) & 63)));
        value.push_back(static_cast<char>(0x80 | (c & 63)));
    } else {
        value.push_back(static_cast<char>(0xF0 | (c >> 18)));
        value.push_back(static_cast<char>(0x80 | ((c >> 12) & 63)));
        value.push_back(static_cast<char>(0x80 | ((c >> 6) & 63)));
        value.push_back(static_cast<char>(0x80 | (c & 63)));
    }
}

static int readEvent(int timeout) {
#ifdef _WIN32
    if (inputChanged) {
        INPUT_RECORD record{};
        DWORD count = 0;
        for (;;) {
            if(timeout>=0 && WaitForSingleObject(inputHandle,timeout)!=WAIT_OBJECT_0)return 0;
            if (!ReadConsoleInputW(inputHandle, &record, 1, &count)) break;
            if (record.EventType == WINDOW_BUFFER_SIZE_EVENT) return keyResize;
            if (record.EventType == KEY_EVENT && record.Event.KeyEvent.bKeyDown) {
                WORD v = record.Event.KeyEvent.wVirtualKeyCode;
                if ((record.Event.KeyEvent.dwControlKeyState & (LEFT_ALT_PRESSED|RIGHT_ALT_PRESSED)) && v==VK_F1) return keyAltF1;
                if ((record.Event.KeyEvent.dwControlKeyState & (LEFT_ALT_PRESSED|RIGHT_ALT_PRESSED)) && v==VK_F2) return keyAltF2;
                const DWORD modifiers=record.Event.KeyEvent.dwControlKeyState;
                if((modifiers&(LEFT_ALT_PRESSED|RIGHT_ALT_PRESSED)) &&
                   !(modifiers&(LEFT_CTRL_PRESSED|RIGHT_CTRL_PRESSED))){
                    if(v=='H')return keyAltH;
                    if(v=='V')return keyAltV;
                }
                if (v==VK_INSERT) return keyInsert;
                if (record.Event.KeyEvent.dwControlKeyState & SHIFT_PRESSED) {
                    if(v==VK_UP) return keyShiftUp;
                    if(v==VK_DOWN) return keyShiftDown;
                }
                if (v >= VK_F1 && v <= VK_F10) return 1000 + 59 + (v - VK_F1);
                if (v == VK_UP) return keyUp;
                if (v == VK_DOWN) return keyDown;
                if (v == VK_LEFT) return keyLeft;
                if (v == VK_RIGHT) return keyRight;
                if (v == VK_PRIOR) return keyPageUp;
                if (v == VK_NEXT) return keyPageDown;
                if (v == VK_HOME) return keyHome;
                if (v == VK_END) return keyEnd;
                WCHAR ch = record.Event.KeyEvent.uChar.UnicodeChar;
                static WCHAR high=0;
                if(ch>=0xd800&&ch<=0xdbff){high=ch;continue;}
                if(high&&ch>=0xdc00&&ch<=0xdfff){
                    int point=0x10000+((high-0xd800)<<10)+(ch-0xdc00);
                    high=0;
                    return unicodeBase+point;
                }
                high=0;
                if(ch && !(ch>=0xdc00&&ch<=0xdfff))return ch<128?ch:unicodeBase+ch;
            }
            if (record.EventType == MOUSE_EVENT) {
                const auto& mouse=record.Event.MouseEvent;
                const bool wheel=mouse.dwEventFlags==MOUSE_WHEELED;
                if(!wheel && (mouse.dwEventFlags || !(mouse.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)))continue;
                CONSOLE_SCREEN_BUFFER_INFO info{};
                if(!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE),&info))continue;
                const int x=mouse.dwMousePosition.X-info.srWindow.Left+1;
                const int y=mouse.dwMousePosition.Y-info.srWindow.Top+1;
                if(x<1 || x>4095 || y<1 || y>4095)continue;
                if(wheel){
                    static int remainder=0;
                    remainder+=static_cast<SHORT>(HIWORD(mouse.dwButtonState));
                    const int steps=-remainder/WHEEL_DELTA;
                    remainder%=WHEEL_DELTA;
                    if(!steps)continue;
                    return WheelEvent{x,y,steps}.encode();
                }
                if(y<=243)return keyMouse+(y<<12)+x;
            }
        }
    }
    if(timeout>=0 && !_kbhit()){std::this_thread::sleep_for(std::chrono::milliseconds(timeout));return 0;}
    int c = _getch();
    if (c == 0 || c == 224) return 1000 + _getch();
    return c;
#else

    const auto size = terminalSize();
    for (;;) {
        if (!terminalInput.buffered() && !ready(timeout<0?200:timeout)) {
            if(timeout>=0)return 0;
            if (terminalSize() != size) return keyResize;
            continue;
        }
        const int event = terminalInput.next(readByte);
        if (event || timeout>=0) return event;
    }
#endif
}

// The next event supersedes any previous dismissal, including nested dialogs.
bool lastDialogCancelled() { return cancelled; }

int readKey() {
    int event;
    do { event = readEvent(); } while(WheelEvent::isWheel(event));
    cancelled = event == 27;
    return event;
}

int idleKey(int timeoutMs){
    // Keep resize detection responsive even during a long wait for disk updates.
    const auto size=terminalSize();
    while(timeoutMs>0){
        const int slice=std::min(timeoutMs,150);
        const int event=readEvent(slice);
        if(event){
            cancelled=event==27;
            return event;
        }
        if(terminalSize()!=size)break;
        timeoutMs-=slice;
    }
    return keyResize;
}

// Explicit diagnostics only. Never log keystrokes to disk or dispatch actions.
void testKeys() {
    std::cout << "F1-F10 keyboard test / Проверка F1-F10. Esc = exit / выход\n";
    for (;;) {
        std::cout << std::flush;
#ifdef _WIN32
        int key = readKey();
#else
        std::string bytes;
        int key = terminalInput.next([&](int timeout){
            const int c=readByte(timeout);
            if(c>=0)bytes.push_back(static_cast<char>(c));
            return c;
        });
        if(!bytes.empty() && (bytes[0]==27 || (unsigned char)bytes[0]>=128)){
            constexpr char hex[]="0123456789ABCDEF";
            for(unsigned char c:bytes)std::cout << hex[c>>4] << hex[c&15] << ' ';
        }
#endif
        if(key==27)break;
        if(key>=keyF1 && key<=keyF10)std::cout << "F" << key-keyF1+1;
        else std::cout << (key ? "other key" : "unknown sequence");
        std::cout << '\n';
    }
}

static FormResult finishForm(bool accepted, const std::string& value,const std::string& second) {
    cancelled = !accepted;
    return accepted ? FormResult{true,value,second} : FormResult{};
}

static std::string trimWidth(const std::string& value, size_t max, bool fromRight) {
    auto width = [](const std::string& s) {
        size_t n = 0;
        for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
        return n;
    };
    if (width(value) <= max) return value;
    if (!max) return {};
    if (fromRight) {
        size_t pos = value.size(), count = 0;
        for (size_t i = value.size(); i > 0; --i) {
            size_t p = i - 1;
            if ((static_cast<unsigned char>(value[p]) & 0xC0) != 0x80 && ++count > max) {
                pos = p + 1;
                while(pos<value.size()&&((unsigned char)value[pos]&192)==128)++pos;
                break;
            }
        }
        return value.substr(pos);
    }
    size_t pos = 0, count = 0;
    for (size_t i = 0; i < value.size(); ++i)
        if ((static_cast<unsigned char>(value[i]) & 0xC0) != 0x80 && ++count > max) {
            pos = i;
            break;
        }
    return value.substr(0, pos);
}

static std::string pad(const std::string& value, size_t width) {
    size_t n = 0;
    for (unsigned char c : value) if ((c & 0xC0) != 0x80) ++n;
    return value + std::string(n < width ? width - n : 0, ' ');
}

static size_t textWidth(const std::string& value) {
    size_t n = 0;
    for (unsigned char c : value) if ((c & 0xC0) != 0x80) ++n;
    return n;
}

static std::string borderStyle(const std::string& background) {
    (void)background;
    return "\x1b[1;30m";
}

static std::string selectedStyle(const std::string& background) {
    (void)background;
    return "\x1b[44;97m";
}

static constexpr const char* dialogInputBackground = "\x1b[106;30m";
static constexpr const char* dialogButtonBackground = "\x1b[47;90m";
static constexpr const char* dialogButtonSelected = "\x1b[44;93m";

static size_t glyphBytes(const std::string& value, size_t offset) {
    if (offset >= value.size()) return 0;
    const unsigned char c = static_cast<unsigned char>(value[offset]);
    if ((c & 0x80) == 0) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

static void printButtonLabel(const std::string& label, bool selected) {
    paint() << (selected ? dialogButtonSelected : dialogButtonBackground);
    const size_t first = glyphBytes(label, 0);
    if (first) {
        // The first glyph is the default mnemonic. It remains visible in
        // yellow across every dialog, as in the classic commander UI.
        paint() << (selected ? "\x1b[93m" : "\x1b[90m") << label.substr(0, first)
                  << (selected ? dialogButtonSelected : dialogButtonBackground)
                  << label.substr(first);
    }
}

// Only the editable cells and the caret inherit the input background.
// Keep one cell of dialog padding inside each vertical border.
static void drawInputRow(const std::string& value, int boxWidth, const std::string& border) {
    const size_t fieldWidth = boxWidth - 4;
    const auto visible = trimWidth(value, fieldWidth - 1, true);
    paint() << dialogBackground << border << "│ "
              << dialogInputBackground << pad(visible + "│", fieldWidth)
              << dialogBackground << border << " │";
}

std::string input(const std::string& title, const std::string& prompt,
                  const std::string& background, const std::string& initial) {
    beginModal();
    std::string value = initial;
    for (;;) {
        auto size = terminalSize();
        int width = std::max(40, size.first), height = std::max(16, size.second);
        int boxWidth = std::min(72, width - 4), boxHeight = 4;
        int x = (width - boxWidth) / 2 + 1, y = (height - boxHeight) / 2 + 1;

        auto at = [](int row, int col) { return "\x1b[" + std::to_string(row) + ";" + std::to_string(col) + "H"; };
        const std::string line = borderStyle(background);
        paint() << at(y, x) << dialogHeading(boxWidth,title)
                  << at(y + 1, x) << dialogBackground << "\x1b[30m" << "│ " << pad(trimWidth(prompt, boxWidth - 4, false), boxWidth - 4) << " │"
                  << at(y + 2, x);
        drawInputRow(value, boxWidth, line);
        paint()<<at(y+3,x)<<dialogBackground<<line<<"└"<<rule(boxWidth-2)<<"┘\x1b[0m"<<std::flush;
        int c = readKey();
        if (c == 13) return value;
        if (c == 27) return {};
        if (c == 8) {
            if (!value.empty()) {
                size_t p = value.size() - 1;
                while (p && (static_cast<unsigned char>(value[p]) & 0xC0) == 0x80) --p;
                value.erase(p);
            }
        } else appendInputChar(value, c);
    }
}

FormResult form(const std::string& title, const std::string& prompt,
                const std::string& background, const std::string& initial,
                const std::vector<std::string>& buttons,
                const std::string& secondPrompt,const std::string& secondInitial,bool secret) {
    beginModal();
    if (buttons.empty()) return {};
    const bool two=!secondPrompt.empty();
    const int actions=two?6:4;
    std::string first=initial,second=secondInitial;
    struct ClearFields {
        bool secret;
        std::string &a,&b;
        ~ClearFields(){
            if(secret)for(auto field:{&a,&b}){
                volatile char* bytes=field->data();
                for(size_t i=0;i<field->size();++i)bytes[i]=0;
            }
        }
    } clear{secret,first,second};
    bool editingSecond=false;
    size_t button = 0;
    for (;;) {
        auto size = terminalSize();
        int width = std::max(40, size.first), height = std::max(16, size.second);
        int boxWidth = std::min(86, width - 4), boxHeight = actions+2;
        int x = (width - boxWidth) / 2 + 1, y = (height - boxHeight) / 2 + 1;

        auto at = [](int row, int col) { return "\x1b[" + std::to_string(row) + ";" + std::to_string(col) + "H"; };
        const std::string line = borderStyle(background);
        paint()<<at(y,x)<<dialogHeading(boxWidth,title);
        auto field=[&](int row,const std::string& label,const std::string& text,bool active){
            const int room=boxWidth-4;
            paint()<<at(row,x)<<"\x1b[0m"<<dialogBackground<<line<<"│ "
                   <<pad(trimWidth(label,room,false),room)<<" │"<<at(row+1,x);
            if(active)drawInputRow(text,boxWidth,line);
            else paint()<<"│ "<<"\x1b[0;107;30m"<<pad(trimWidth(text,room,true),room)
                        <<dialogBackground<<line<<" │";
        };
        field(y+1,prompt,secret?std::string(textWidth(first),'*'):first,!editingSecond);
        if(two)field(y+3,secondPrompt,secret?std::string(textWidth(second),'*'):second,editingSecond);
        paint()<<at(y+actions-1,x)<<dialogBackground<<line<<"├"<<rule(boxWidth-2)<<"┤";
        std::string buttonLine;
        for (size_t i = 0; i < buttons.size(); ++i) {
            if (i) buttonLine += "   ";
            buttonLine += (i == button ? "< " : "  ") + buttons[i] + (i == button ? " >" : "  ");
        }
        const size_t buttonWidth = textWidth(buttonLine);
        const size_t buttonLeft = buttonWidth < size_t(boxWidth - 2) ? (boxWidth - 2 - buttonWidth) / 2 : 0;
        paint() << at(y + actions, x) << dialogBackground << "\x1b[30m" << "│" << std::string(buttonLeft, ' ');
        size_t pos = 0;
        for (size_t i = 0; i < buttons.size(); ++i) {
            const std::string part = (i == button ? "< " : "  ") + buttons[i] + (i == button ? " >" : "  ");
            paint() << (i == button ? dialogButtonSelected : dialogButtonBackground);
            paint() << (i == button ? "< " : "  ");
            printButtonLabel(buttons[i], i == button);
            paint() << (i == button ? " >" : "  ");
            pos += textWidth(part);
            if (i + 1 < buttons.size()) { paint() << dialogBackground << "\x1b[30m   "; pos += 3; }
        }
        if (pos + buttonLeft < size_t(boxWidth - 2)) paint() << dialogBackground << std::string(boxWidth - 2 - pos - buttonLeft, ' ');
        paint() << dialogBackground << "\x1b[30m│"
                  << at(y + actions+1, x) << dialogBackground << line << "└" << rule(boxWidth-2) << "┘\x1b[0m" << std::flush;
        int c = readKey();
        if(c==keyResize)continue;
        if(c>=keyMouse&&c<keyResize){
            int v=c-keyMouse,mx=(v&4095)-x-1-int(buttonLeft),my=v>>12;
            if(two && (v&4095)>x && (v&4095)<x+boxWidth-1 && my>=y+1 && my<=y+4)
                editingSecond=my>=y+3;
            if(my==y+actions){
                for(size_t i=0;i<buttons.size();++i){
                    int w=4;
                    for(unsigned char b:buttons[i])if((b&192)!=128)++w;
                    if(mx>=0&&mx<w)return finishForm(i==0,first,second);
                    mx-=w+3;
                }
            }
            continue;
        }
        if(two && (c==9 || c==keyUp || c==keyDown)){editingSecond=!editingSecond;continue;}
        if(c==9)c=keyRight;
        if(secret && two && c==13 && !editingSecond && button==0 && second.empty()){
            editingSecond=true;continue;
        }
        if(c==13)return finishForm(button==0,first,second);
        if(c==27)return finishForm(false,first,second);
        auto& value=editingSecond?second:first;
        if (c == keyLeft || c == 1000 + 'K') button = button ? button - 1 : buttons.size() - 1;
        else if (c == keyRight || c == 1000 + 'M') button = (button + 1) % buttons.size();
        else if (c == 8) {
            if (!value.empty()) { size_t p = value.size() - 1; while (p && (static_cast<unsigned char>(value[p]) & 0xC0) == 0x80) --p; value.erase(p); }
        } else appendInputChar(value, c);
    }
}

static std::vector<std::string> wrapDescription(std::string text,size_t width){
    std::vector<std::string> lines;
    while(textWidth(text)>width){
        auto part=trimWidth(text,width,false);
        const auto space=text.rfind(' ',part.size());
        if(space!=std::string::npos && space>0)part.resize(space);
        lines.push_back(part);
        text.erase(0,part.size());
        if(!text.empty() && text.front()==' ')text.erase(0,1);
    }
    if(!text.empty())lines.push_back(text);
    return lines;
}

// Help is a modal reader with an index. Wrap at the current cell width,
// without changing the horizontal layout used by the F3 file viewer.
void showHelp(const std::vector<HelpTopic>& topics,bool ru,const std::string& background,
              const std::function<void()>& redraw){
    if(topics.empty())return;
    beginModal();
    const int count=int(topics.size());
    const std::string title=ru?"Справка":"Help";
    int current=0,top=0;
    bool index=true;
    for(;;){
        redraw();
        auto [cols,rows]=terminalSize();
        const int width=std::min(86,std::max(40,cols)-2);
        const int height=std::min(index?count+4:28,std::max(16,rows)-1);
        const int x=(std::max(40,cols)-width)/2+1;
        const int y=(std::max(16,rows)-height)/2+1;
        const int visible=height-4,room=width-4;
        auto at=[&](int row){return "\x1b["+std::to_string(y+row)+";"+std::to_string(x)+"H";};
        std::vector<std::string> lines;
        if(index){
            for(int i=0;i<count;++i)
                lines.push_back(std::string(1,topics[i].shortcut)+"  "+topics[i].title);
            top=std::max(0,current-visible+1);
        }else{
            std::istringstream input(topics[current].text);
            std::string line;
            while(std::getline(input,line)){
                if(line.empty()){lines.emplace_back();continue;}
                for(auto& part:wrapDescription(line,room))lines.push_back(std::move(part));
            }
        }
        const int last=std::max(0,int(lines.size())-visible);
        top=std::clamp(top,0,last);
        auto caption=index?title+" · ZPAQ-fm":topics[current].title;
        if(!index && last)caption+="  "+std::to_string(top+visible)+"/"+std::to_string(lines.size());
        const auto frame=std::string("\x1b[0m")+dialogBackground+borderStyle(background);
        paint()<<at(0)<<dialogHeading(width,caption);
        for(int i=0;i<visible;++i){
            const int pos=top+i;
            auto text=pos<int(lines.size())?lines[pos]:"";
            auto color=index && pos==current?selectedStyle(background):
                !index && (pos==0 || text.rfind("F9 ",0)==0)?std::string("\x1b[0;47;34m"):
                std::string("\x1b[0;47;30m");
            paint()<<at(i+1)<<frame<<"│ "<<color<<pad(trimWidth(text,room,false),room)<<frame<<" │";
        }
        const std::string hint=index?(ru?"↑↓  Enter Открыть   Esc Выход":"↑↓  Enter Open   Esc Exit"):
            (ru?"← → Темы  ↑↓ Текст  Esc К списку":"← → Topics  ↑↓ Scroll  Esc Index");
        paint()<<at(height-3)<<frame<<"├"<<rule(width-2)<<"┤"
               <<at(height-2)<<frame<<"│ "<<"\x1b[0;47;34m"<<pad(trimWidth(hint,room,false),room)
               <<frame<<" │"<<at(height-1)<<frame<<"└"<<rule(width-2)<<"┘\x1b[0m"<<std::flush;
        int c=readKey();
        if(c==keyResize)continue;
        if(c==keyF10 || (index && c==27))return;
        if(c==27 || c==keyF1){index=true;top=0;continue;}
        if(c>=keyMouse && c<keyResize){
            int event=c-keyMouse,mx=(event&4095)-x,my=(event>>12)-y;
            if(mx<=0 || mx>=width-1)continue;
            if(my==height-2 && mx>=width/2){if(index)return;index=true;top=0;}
            else if(index && my>0 && my<=visible && top+my-1<count){
                current=top+my-1;index=false;top=0;
            }
            continue;
        }
        if(index){
            const int shortcut=c>='a' && c<='z'?c-'a'+'A':c;
            for(int n=0;n<count;++n)if(topics[n].shortcut==shortcut){
                current=n;c=13;break;
            }
            if(c==13 || c==keyRight){index=false;top=0;}
            else if(c==keyUp || c==keyDown)current=menuStep(current,count,c==keyUp?-1:1);
            else if(c==keyHome || c==keyPageUp)current=0;
            else if(c==keyEnd || c==keyPageDown)current=count-1;
        }else if(c==keyLeft || c==keyRight || c==9){
            current=menuStep(current,count,c==keyLeft?-1:1);top=0;
        }else if(c==keyUp)--top;
        else if(c==keyDown)++top;
        else if(c==keyPageUp)top-=visible;
        else if(c==keyPageDown || c==' ')top+=visible;
        else if(c==keyHome)top=0;
        else if(c==keyEnd)top=last;
    }
}

static void drawDescription(int x,int y,int width,int rows,const std::string& title,
                            const std::vector<std::string>& lines){
    const std::string white="\x1b[0;107;30m",edge="\x1b[0;107;90m";
    auto at=[&](int row){return "\x1b["+std::to_string(y+row)+";"+std::to_string(x)+"H";};
    paint()<<at(0)<<dialogHeading(width,title,white);
    for(int i=0;i<rows;++i)
        paint()<<at(i+1)<<edge<<"│ "<<white<<pad(i<int(lines.size())?lines[i]:"",width-4)<<edge<<" │";
    paint()<<at(rows+1)<<edge<<"└"<<rule(width-2)<<"┘\x1b[0m";
}
void descriptionBox(int x,int y,int width,int rows,const std::string& title,const std::string& text){
    drawDescription(x,y,width,rows,title,wrapDescription(text,width-4));
}

int describedSelect(const std::string& title,const std::string& subtitle,
                    const std::vector<DescribedItem>& items,int initial,
                    const std::function<void()>& redraw,bool horizontal){
    beginModal();
    const int count=int(items.size());
    if(!count)return -1;
    horizontal=horizontal && count==2;
    int current=std::clamp(initial,0,count-1),first=0,helpRows=0;
    std::pair<int,int> previous{};
    std::vector<std::vector<std::string>> descriptions;
    const std::string panel="\x1b[0;47;30m";
    for(;;){
        const auto size=terminalSize();
        const int available=std::min(58,size.first-2);
        const int box=horizontal && available%2==0?available-1:available;
        const int inner=box-2,content=inner-2,half=(inner-1)/2;
        if(size!=previous){
            if(redraw)redraw();
            previous=size;
            descriptions.clear();
            helpRows=2;
            for(const auto& item:items){
                descriptions.push_back(wrapDescription(item.description,content));
                helpRows=std::max(helpRows,int(descriptions.back().size()));
            }
        }
        const int visible=horizontal?1:std::min(count,std::max(1,size.second-helpRows-4));
        first=std::clamp(first,std::max(0,current-visible+1),std::min(current,count-visible));
        const int x=(size.first-box)/2+1,y=(size.second-visible-helpRows-4)/2+1;
        auto at=[&](int row){
            return "\x1b["+std::to_string(y+row)+";"+std::to_string(x)+"H";
        };

        auto line=[&](int row,const std::string& style,const std::string& text,bool selected){
            paint()<<at(row)<<style<<"\x1b[90m│ "<<(selected?dialogButtonSelected:style)
                   <<pad(trimWidth(text,content,false),content)<<style<<"\x1b[90m │";
        };
        paint()<<at(0)<<dialogHeading(box,title,panel);
        if(horizontal){
            paint()<<at(1)<<panel<<"\x1b[90m│";
            for(int i=0;i<2;++i){
                auto label=trimWidth(items[i].label,half,false);
                int gap=half-int(textWidth(label));
                paint()<<(i==current?dialogButtonSelected:panel)<<std::string(gap/2,' ')<<label
                       <<std::string(gap-gap/2,' ')<<panel<<"\x1b[90m│";
            }
        }else for(int i=0;i<visible;++i)
            line(i+1,panel,items[first+i].label,first+i==current);
        paint()<<at(visible+1)<<panel<<"\x1b[90m└"<<rule(inner)<<"┘";
        drawDescription(x,y+visible+2,box,helpRows,subtitle,descriptions[current]);
        paint()<<std::flush;
        const int c=readKey();
        if(c==27||c==keyF10)return -1;
        if(c==13)return current;
        if(horizontal && (c==keyLeft||c==keyRight||c==9))current=1-current;
        else if(c==keyUp||c==keyDown)current=menuStep(current,count,c==keyUp?-1:1);
        else if(c==keyHome||c==keyPageUp)current=0;
        else if(c==keyEnd||c==keyPageDown)current=count-1;
        else if(c>=keyMouse && c<keyResize){
            const int v=c-keyMouse,mx=v&4095,r=(v>>12)-y-1;
            if(mx>x && mx<x+box-1 && r>=0 && r<visible){
                if(!horizontal)current=first+r;
                else if(mx!=x+half+1)current=mx<x+half+1?0:1;
            }
        }
    }
}

ChecksumChoice checksumDialog(const std::vector<DescribedItem>& algorithms,
                              ChecksumChoice value, bool ru,
                              const std::function<void()>& redraw) {
    beginModal();
    const int count=int(algorithms.size());
    if(!count)return {};
    value.algorithm=std::clamp(value.algorithm,0,count-1);
    if(value.perFile)value.perDirectory=false;
    const std::string title=ru?"Создание контрольных сумм":"Create checksums";
    const std::string labels[]={ru?"По файлу сумм на каждый файл":"One manifest per file",
                                ru?"По файлу сумм на каталог":"One manifest per directory",
                                ru?"Unix-формат (LF, разделитель /)":"Unix format (LF, / separator)"};
    const std::string ok="< OK >",cancel=ru?"< Отмена >":"< Cancel >";
    const std::string base="\x1b[0;47;30m",frame="\x1b[0;47;90m";
    enum Focus {List,Options,Accept,Cancel};
    int focus=List,option=0,first=0,helpRows=0;
    std::vector<std::vector<std::string>> descriptions;
    std::pair<int,int> previous{};
    auto toggle=[&]{
        if(option==0){value.perFile=!value.perFile; if(value.perFile)value.perDirectory=false;}
        if(option==1){value.perDirectory=!value.perDirectory; if(value.perDirectory)value.perFile=false;}
        if(option==2)value.unixFormat=!value.unixFormat;
    };
    for(;;){
        const auto [width,height]=terminalSize();
        const int box=std::min(56,width-2);
        if(previous!=std::make_pair(width,height)){
            redraw();
            previous={width,height};
            descriptions.clear();
            helpRows=1;
            for(const auto& item:algorithms){
                descriptions.push_back(wrapDescription(item.description,box-4));
                helpRows=std::max(helpRows,int(descriptions.back().size()));
            }
        }
        const int visible=std::min(count,std::max(1,height-11-helpRows)),rows=visible+9;
        first=std::clamp(first,std::max(0,value.algorithm-visible+1),std::min(value.algorithm,count-visible));
        const int inner=box-2,x=(width-box)/2+1,y=(height-rows-helpRows-2)/2+1;
        const int options=visible+2,buttons=options+5;
        const int okX=x+(box-int(textWidth(ok)+textWidth(cancel))-4)/2,cancelX=okX+int(textWidth(ok))+4;
        auto at=[&](int row,int col=0){
            return "\x1b["+std::to_string(y+row)+";"+std::to_string(x+col)+"H";
        };
        auto row=[&](int n,const std::string& text,bool active){
            paint()<<at(n)<<frame<<"│ "<<(active?dialogButtonSelected:base)
                   <<pad(trimWidth(text,inner-2,false),inner-2)<<frame<<" │";
        };
        paint()<<at(0)<<dialogHeading(box,title);
        for(int r=0;r<visible;++r){
            const int index=first+r;
            const bool chosen=index==value.algorithm;
            auto name=algorithms[index].label;
            std::replace(name.begin(),name.end(),'_','-');
            auto label=(chosen?"(*) ":"( ) ")+name;
            if(visible==count || !chosen){
                const auto note=index==0?"SFV":(name=="BLAKE3"?"256":name=="MD5"?"128":name=="SHA1"?"160":name.substr(name.size()-3));
                label=pad(label,17)+note+(index==0?"":(ru?" бит":" bits"));
            }
            if(visible<count && chosen)label+="  "+std::to_string(index+1)+"/"+std::to_string(count);
            row(1+r,label,focus==List && chosen);
        }
        paint()<<at(options-1)<<dialogHeading(box,ru?"Параметры":"Options",dialogBackground,false,true);
        const bool checked[]={value.perFile,value.perDirectory,value.unixFormat};
        for(int i=0;i<3;++i)
            row(options+i,(checked[i]?"[x] ":"[ ] ")+labels[i],focus==Options && option==i);
        row(options+3,ru?"Кодировка имён файлов: UTF-8":"Filename encoding: UTF-8",false);
        paint()<<at(buttons-1)<<frame<<"├"<<rule(inner)<<"┤"
               <<at(buttons)<<frame<<"│"<<std::string(inner,' ')<<"│"
               <<at(buttons,okX-x)<<(focus==Accept?dialogButtonSelected:base)<<ok
               <<at(buttons,cancelX-x)<<(focus==Cancel?dialogButtonSelected:base)<<cancel
               <<at(rows-1)<<frame<<"└"<<rule(inner)<<"┘\x1b[0m";
        drawDescription(x,y+rows,box,helpRows,ru?"Описание алгоритма":"Algorithm description",descriptions[value.algorithm]);
        paint()<<std::flush;
        const int c=readKey();
        if(c==27 || c==keyF10)return {};
        if(c==13 || (c==' ' && focus>=Accept))return focus==Cancel?ChecksumChoice{}:value;
        if(c=='\t')focus=(focus+1)%4;
        else if(c==keyLeft || c==keyRight){
            if(focus>=Accept)focus=focus==Accept?Cancel:Accept;
            else focus=focus==List?Options:List;
        }else if(c==keyUp || c==keyDown){
            const int delta=c==keyDown?1:-1;
            if(focus==List)value.algorithm=menuStep(value.algorithm,count,delta);
            else if(focus==Options)option=menuStep(option,3,delta);
            else focus=focus==Accept?Cancel:Accept;
        }else if(c==keyHome || c==keyEnd){
            if(focus==Options)option=c==keyHome?0:2;
            else{focus=List;value.algorithm=c==keyHome?0:count-1;}
        }else if(c==keyPageUp || c==keyPageDown){
            focus=List;
            value.algorithm=std::clamp(value.algorithm+(c==keyPageUp?-visible:visible),0,count-1);
        }else if(c==' '||c=='x'||c=='X'){
            if(focus==Options)toggle();
            else{focus=Options;option=0;}
        }else if(c>=keyMouse && c<keyResize){
            const int v=c-keyMouse,mx=v&4095,r=(v>>12)-y;
            if(mx<=x||mx>=x+box-1)continue;
            if(r>=1 && r<=visible){value.algorithm=first+r-1;focus=List;}
            else if(r>=options && r<options+3){focus=Options;option=r-options;toggle();}
            else if(r==buttons){
                if(mx>=okX && mx<okX+int(textWidth(ok)))return value;
                if(mx>=cancelX && mx<cancelX+int(textWidth(cancel)))return {};
            }
        }
    }
}

void aboutDialog(const AboutInfo& info) {
    beginModal();
    constexpr int rows=13;
    const std::string base="\x1b[0;47;30m";
    const std::string frame="\x1b[0;47;90m";
    for(;;){
        const auto [width,height]=terminalSize();
        const int box=std::min(50,width-2),inner=box-2;
        const int x=(width-box)/2+1,y=(height-rows)/2+1;
        auto at=[&](int row){return "\x1b["+std::to_string(y+row)+";"+std::to_string(x)+"H";};
        auto divider=[&](int row,const std::string& text){
            paint()<<at(row)<<dialogHeading(box,text,dialogBackground,false,row!=0);
        };
        auto center=[&](int row,const std::string& text,const std::string& style){
            const int free=inner-int(textWidth(text));
            paint()<<at(row)<<frame<<"│"<<std::string(free/2,' ')<<style<<text
                   <<frame<<std::string(free-free/2,' ')<<"│";
        };
        auto pair=[&](int row,const std::string& left,const std::string& right){
            const int margin=box>=44?2:1;
            const int space=inner-2*margin-int(textWidth(left)+textWidth(right));
            paint()<<at(row)<<frame<<"│"<<std::string(margin,' ')<<base<<left
                   <<std::string(std::max(0,space),' ')<<right<<frame<<std::string(margin,' ')<<"│";
        };
        divider(0,info.title);
        center(1,info.product,"\x1b[0;1;47;34m");
        center(2,info.copyright,base);
        divider(3,info.engines);
        pair(4,info.classic,"Matt Mahoney");
        pair(5,info.franz,"© Franco Corbelli");
        divider(6,info.build);
        center(7,info.platform,base);
        center(8,info.compiler,base);
        center(9,info.timestamp,base);
        divider(10,{});
        const auto button="< "+info.close+" >";
        center(11,button,dialogButtonSelected);
        paint()<<at(12)<<frame<<"└"<<rule(inner)<<"┘\x1b[0m"<<std::flush;
        const int key=readKey();
        if(key==13||key==27||key==keyF10||key==' ')return;
        if(key>=keyMouse && key<keyResize){
            const int mouse=key-keyMouse;
            const int start=x+1+(inner-int(textWidth(button)))/2;
            if((mouse>>12)==y+11 && (mouse&4095)>=start && (mouse&4095)<start+int(textWidth(button)))return;
        }
    }
}

SortChoice sortDialog(const std::string& title, const std::vector<std::string>& choices,
                      const std::string& reverseLabel, const std::string& cancelLabel,
                      SortChoice initial) {
    beginModal();
    const int count=int(choices.size());
    if(!count)return {-1,false};
    int selected=std::clamp(initial.index,0,count-1);
    bool reverse=initial.reverse;
    enum Focus {List,Checkbox,Accept,Cancel};
    int focus=List;
    const std::string ok="< OK >",cancel="< "+cancelLabel+" >";
    const std::string base="\x1b[0;47;30m",frame="\x1b[0;47;90m";
    const int gap=3,buttons=int(textWidth(ok)+textWidth(cancel))+gap;
    for(;;){
        const auto [width,height]=terminalSize();
        const int box=std::min(32,width-4),inner=box-2,rows=count+6;
        const int x=(width-box)/2+1,y=(height-rows)/2+1;
        const int checkRow=count+2,actionRow=count+4;
        const int okX=x+(box-buttons)/2,cancelX=okX+int(textWidth(ok))+gap;
        auto at=[&](int row,int col=0){
            return "\x1b["+std::to_string(y+row)+";"+std::to_string(x+col)+"H";
        };
        auto row=[&](int n,const std::string& text,bool active){
            paint()<<at(n)<<frame<<"│ "<<(active?dialogButtonSelected:base)
                   <<pad(trimWidth(text,inner-2,false),inner-2)<<frame<<" │";
        };
        paint()<<at(0)<<dialogHeading(box,title);
        for(int i=0;i<count;++i)
            row(i+1,(i==selected?"(*) ":"( ) ")+choices[i],focus==List && i==selected);
        paint()<<at(checkRow-1)<<frame<<"├"<<rule(inner)<<"┤";
        row(checkRow,(reverse?"[x] ":"[ ] ")+reverseLabel,focus==Checkbox);
        paint()<<at(actionRow-1)<<frame<<"├"<<rule(inner)<<"┤"
               <<at(actionRow)<<frame<<"│"<<std::string(inner,' ')<<"│"
               <<at(actionRow,okX-x)<<(focus==Accept?dialogButtonSelected:base)<<ok
               <<at(actionRow,cancelX-x)<<(focus==Cancel?dialogButtonSelected:base)<<cancel
               <<at(rows-1)<<frame<<"└"<<rule(inner)<<"┘\x1b[0m"<<std::flush;
        const int c=readKey();
        if(c==27||c==keyF10)return {-1,false};
        if(c==13)return focus==Cancel?SortChoice{-1,false}:SortChoice{selected,reverse};
        if(c=='\t')focus=(focus+1)%4;
        else if(c==' '||c=='x'||c=='X'){
            if(focus==Accept)return {selected,reverse};
            if(focus==Cancel)return {-1,false};
            reverse=!reverse;
        }else if(c==keyHome||c==keyEnd){focus=List;selected=c==keyHome?0:count-1;}
        else if(c==keyLeft||c==keyRight){
            if(focus>=Accept)focus=focus==Accept?Cancel:Accept;
        }else if(c==keyUp||c==keyDown){
            if(focus==List)selected=menuStep(selected,count,c==keyUp?-1:1);
            else focus=List;
        }else if(c>=keyMouse && c<keyResize){
            const int v=c-keyMouse,mx=v&4095,r=(v>>12)-y;
            if(mx<=x||mx>=x+box-1)continue;
            if(r>=1 && r<=count){selected=r-1;focus=List;}
            else if(r==checkRow){reverse=!reverse;focus=Checkbox;}
            else if(r==actionRow){
                if(mx>=okX && mx<okX+int(textWidth(ok)))return {selected,reverse};
                if(mx>=cancelX && mx<cancelX+int(textWidth(cancel)))return {-1,false};
            }
        }
    }
}

static int selectTwo(const std::string& prompt, const std::vector<std::string>& items,
                     const std::string& background, int initial, bool error,
                     const std::string& caption = {}) {
    int current=std::clamp(initial,0,1);
    const bool green=background.find("102")!=std::string::npos; const std::string fill=error?"\x1b[41;97m":(green?"\x1b[102;30m":dialogBackground); const std::string border=error?"\x1b[1;97m":(green?"\x1b[1;30m":borderStyle(background));
    auto at=[](int row,int col){return "\x1b["+std::to_string(row)+";"+std::to_string(col)+"H";};
    const auto buttonWidth=textWidth(items[0])+textWidth(items[1])+8;
    const int gap=3;
    const int preferred=std::max({34,int(textWidth(prompt))+8,int(textWidth(caption))+8,int(buttonWidth)+gap+4});

    for(;;){
        auto [width,height]=terminalSize();
        const int boxWidth=std::min(std::max(40,width)-4,preferred);
        const int action=caption.empty()?1:3;
        const int limit=(boxWidth-4-gap)/2-4;
        const auto left="< "+trimWidth(items[0],limit,false)+" >";
        const auto right="< "+trimWidth(items[1],limit,false)+" >";
        const int buttons=int(textWidth(left)+textWidth(right))+gap;
        const int x=(width-boxWidth)/2+1,y=(height-action-2)/2+1;
        const int inner=boxWidth-2;
        const int start=x+(boxWidth-buttons)/2;
        paint()<<at(y,x)<<dialogHeading(boxWidth,caption.empty()?prompt:caption,fill,error);
        if(!caption.empty()){
            const auto question=trimWidth(prompt,inner,false);
            const int spaces=inner-int(textWidth(question));
            paint()<<at(y+1,x)<<fill<<border<<"│"<<std::string(spaces/2,' ')<<question
                   <<std::string(spaces-spaces/2,' ')<<"│"
                   <<at(y+2,x)<<"├"<<rule(inner)<<"┤";
        }
        paint()<<at(y+action,x)<<fill<<border<<"│"<<std::string(inner,' ')<<"│"
               <<at(y+action,start)<<(current==0?"\x1b[44;93m":"\x1b[47;90m")<<left
               <<"\x1b[0m"<<fill<<std::string(gap,' ')<<(current==1?"\x1b[44;93m":"\x1b[47;90m")<<right
               <<"\x1b[0m"<<at(y+action+1,x)<<fill<<border<<"└"<<rule(inner)<<"┘\x1b[0m"<<std::flush;
        int c=readKey();
        if(c>=keyMouse && c<keyResize){
            const int v=c-keyMouse,mx=v&4095;
            if((v>>12)==y+action){
                if(mx>=start && mx<start+int(textWidth(left)))return 0;
                if(mx>=start+buttons-int(textWidth(right)) && mx<start+buttons)return 1;
            }
        }
        if(c==27||c==keyF10||c==13){

            return c==13?current:-1;
        }
        if(c==keyLeft||c==keyRight||c==keyUp||c==keyDown||c==9)current=1-current;
    }
}

bool confirm(const std::string& title, const std::string& prompt,
             const std::string& yes, const std::string& no) {
    beginModal();
    return selectTwo(prompt,{yes,no},{},0,true,title)==0;
}

int select(const std::string& title, const std::vector<std::string>& items,
           const std::string& background, int initial,
           const std::vector<bool>& disabled, bool error, bool forceVertical,int hintRGB,const std::function<void()>& redraw) {
    beginModal();
    if (items.empty()) return -1;
    if (items.size()==2&&!forceVertical&&disabled.empty()) return selectTwo(title,items,background,initial,error);
    int current = std::clamp(initial, 0, static_cast<int>(items.size()) - 1);
    std::string hintStyle="\x1b[41;90m";
    if(hintRGB>=0){
        int r=(hintRGB>>16)&255,g=(hintRGB>>8)&255,b=hintRGB&255;
        hintStyle=std::string("\x1b[0;")+(299*r+587*g+114*b>145000?"40":"107")+
            ";38;2;"+std::to_string(r)+";"+std::to_string(g)+";"+std::to_string(b)+"m";
    }
    auto isDisabled=[&](int i){return i>=0&&i<(int)disabled.size()&&disabled[(size_t)i];};
    auto move=[&](int direction){
        current=menuStep(current,int(items.size()),direction,isDisabled);
    };
    if(isDisabled(current))move(1);
    if(current<0)return -1;
    int width=0,height=0,boxWidth=0,boxHeight=0,x=0,y=0,first=0;
    const std::string fill = error ? "\x1b[41;97m" : dialogBackground;
    const std::string border = error ? "\x1b[1;97m" : borderStyle(background);
    auto at=[](int row,int col){return "\x1b["+std::to_string(row)+";"+std::to_string(col)+"H";};
    auto drawRow=[&](int index){
        if(index<first||index>=first+boxHeight-2)return;
        const int row=index-first+1; std::string text=index<(int)items.size()?items[(size_t)index]:"";
        paint()<<at(y+row,x)<<fill<<(error?"\x1b[97m":"\x1b[30m")<<"│"
                 <<(index==current?selectedStyle(background):(isDisabled(index)?hintStyle:(error?"\x1b[41;97m":"\x1b[47;30m")))
                 <<pad(trimWidth(text,boxWidth-2,false),boxWidth-2)<<fill<<(error?"\x1b[97m":"\x1b[30m")<<"│";
    };
    auto drawAll=[&](){
        if(redraw)redraw();
        auto size=terminalSize();width=std::max(40,size.first);height=std::max(16,size.second);
        size_t contentWidth=textWidth(title)+4;for(const auto& item:items)contentWidth=std::max(contentWidth,textWidth(item));
        boxWidth=std::min(64,std::min(std::max(24,static_cast<int>(contentWidth)+2),width-4));
        boxHeight=std::min(height-2,static_cast<int>(items.size())+2);x=(width-boxWidth)/2+1;y=std::max(1,(height-boxHeight)/2);
        paint()<<at(y,x)<<dialogHeading(boxWidth,title,fill,error);
        first=std::clamp(current-(boxHeight-3),0,std::max(0,(int)items.size()-(boxHeight-2)));
        for(int i=0;i<boxHeight-2;++i)drawRow(first+i);
        paint()<<at(y+boxHeight-1,x)<<fill<<border<<"└"<<rule(boxWidth-2)<<"┘\x1b[0m"<<std::flush;
    };
     drawAll();
    for(;;){
        int previous=current,c=readKey();
        // Drive selectors are also quick-access buttons: pressing the drive
        // letter activates the matching entry immediately.
        if((title.find("Выбор диска")!=std::string::npos||title.find("Select drive")!=std::string::npos)&&((c>='a'&&c<='z')||(c>='A'&&c<='Z'))){char wanted=(char)std::toupper((unsigned char)c);for(size_t i=0;i<items.size();++i){if(!isDisabled(int(i))&&!items[i].empty()&&(char)std::toupper((unsigned char)items[i][0])==wanted){return (int)i;}}}
        if(c==keyResize){drawAll();continue;}
        if(c>=keyMouse&&c<keyResize){int v=c-keyMouse,mx=v&4095,row=(v>>12)-y-1;if(mx>x&&mx<x+boxWidth-1&&row>=0&&first+row<(int)items.size()&&row<boxHeight-2&&!isDisabled(first+row)){previous=current;current=first+row;drawRow(previous);drawRow(current);paint()<<std::flush;continue;}continue;}
        if(c==13){return current;}
        if(c==27){return -1;}
        if(c==keyUp||c==1000+'H')move(-1);else if(c==keyDown||c==1000+'P')move(1);
        if(c==keyHome||c==keyEnd||c==keyPageUp||c==keyPageDown){
            if(c==keyHome)current=0;
            if(c==keyEnd)current=(int)items.size()-1;
            if(c==keyPageUp)current=std::max(0,current-(boxHeight-2));
            if(c==keyPageDown)current=std::min((int)items.size()-1,current+boxHeight-2);
            if(isDisabled(current))move(current<previous?1:-1);
        }
        if(current<first||current>=first+boxHeight-2){drawAll();continue;}
        if(previous!=current){drawRow(previous);drawRow(current);paint()<<std::flush;}
    }
}

} // namespace zfm::console
