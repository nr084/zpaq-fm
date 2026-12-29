#include "console_gui.h"
#include "screen_buffer.h"

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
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
static DWORD oldInputMode = 0;
static bool inputChanged = false;
#else
static bool posixMouse = false;
static termios posixOld{};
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
        if (SetConsoleMode(inputHandle, next)) inputChanged = true;
    }
#else
    terminalInput = TerminalInput(std::getenv("SSH_TTY") || std::getenv("SSH_CONNECTION") ||
                                  std::getenv("SSH_CLIENT"), std::getenv("TERM") && std::string_view(std::getenv("TERM"))=="vt52");
    if (tcgetattr(STDIN_FILENO, &posixOld) != 0)
        throw std::runtime_error("Interactive terminal required. For SSH use ssh -t host zfm");
    {
        termios raw = posixOld;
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
#ifdef _WIN32
    std::cout<<"\x1b[0m\x1b[?25h"<<std::flush;
    if (inputChanged && inputHandle != INVALID_HANDLE_VALUE)
        SetConsoleMode(inputHandle, oldInputMode);
#else
    if(posixRaw)tcsetattr(STDIN_FILENO,TCSANOW,&posixOld);
    if (posixMouse) std::cout << "\x1b[?1000l\x1b[?1006l\x1b[0m\x1b[?25h" << std::flush;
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
static std::string dialogHeading(int width,const std::string& title,
                                 const std::string& fill=dialogBackground,
                                 bool error=false,bool divider=false){
    const int limit=std::max(1,width-6);
    auto label=title;
    if(textWidth(label)>size_t(limit))
        label=trimWidth(label,limit-1,false)+"…";
    if(!label.empty())label=" "+label+" ";
    const int free=width-2-int(textWidth(label));
    const auto frame="\x1b[0m"+fill+(error?"\x1b[1;97m":"\x1b[90m");
    return frame+(divider?"├":"┌")+rule(free/2)+(error?"\x1b[97m":"\x1b[34m")
           +label+frame+rule(free-free/2)+(divider?"┤":"┐")+"\x1b[0m";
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
        paint()<<at(1,1)<<dialogHeading(w,header);
        for(int r=0;r<rows;++r){size_t i=top+(size_t)r;std::string row=i<lines.size()?lines[i]:"";std::string rowStyle="\x1b[97m";if(row.rfind("OK",0)==0)rowStyle="\x1b[92m";else if(row.rfind("BAD",0)==0||row.rfind("MISSING",0)==0||row.rfind("ERROR",0)==0)rowStyle="\x1b[91m";paint()<<at(r+2,1)<<body<<rowStyle<<pad(trimWidth(row,w,false),w)<<"\x1b[0m";}
        const std::vector<std::string> buttons={"1 Помощь","2 Перейти","3 Начало","4 Конец","8 Кодировка","0 Выход"};
        paint()<<at(h,1); const int separators=(int)buttons.size()-1,usable=std::max(1,w-separators),base=usable/(int)buttons.size(),extra=usable%(int)buttons.size();
        for(size_t i=0;i<buttons.size();++i){int cw=base+(i<(size_t)extra?1:0);std::string b=trimWidth(buttons[i],(size_t)cw,false);paint()<<"\x1b[46;30m\x1b[33m"<<(b.empty()?"":b.substr(0,1))<<"\x1b[30m"<<pad(b.size()>1?b.substr(1):"",(size_t)std::max(0,cw-(int)std::min<size_t>(1,b.size())));if(i+1<buttons.size())paint()<<"\x1b[40;37m ";}
        paint()<<"\x1b[0m"<<std::flush;
        int c=readKey(); if(c==27||c==1068){return;} if(c==1060){std::string value=input("Перейти к строке","Номер строки",background,std::to_string(top+1));try{size_t lineNo=std::stoull(value);if(lineNo>0)top=std::min(lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0,lineNo-1);}catch(...){}} else if(c==1066){const std::vector<std::string> encodings={"UTF-8","Windows-1251","OEM 866","ASCII"};int n=select("Кодировка",encodings,background,encoding=="UTF-8"?0:encoding=="Windows-1251"?1:encoding=="OEM 866"?2:3);if(n>=0)encoding=encodings[(size_t)n];} else if(c==1061)top=0; else if(c==1062)top=lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0; else if(c==keyUp&&top) --top; else if(c==keyDown&&top+(size_t)rows<lines.size())++top; else if(c==keyHome)top=0; else if(c==keyEnd)top=lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0; else if(c==1000+73)top=top>static_cast<size_t>(rows)?top-rows:0; else if(c==1000+81)top=std::min(lines.size()>static_cast<size_t>(rows)?lines.size()-rows:0,top+(size_t)rows);
    }
}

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
constexpr char spinner[]="|/-\\";

class Activity {
    std::mutex lock;
    std::condition_variable wake;
    bool stopped=false;
    std::thread worker;
public:
    explicit Activity(const std::atomic<int>& percent){
        const auto box=ProgressBox::layout(terminalSize());
        const auto position="\x1b["+std::to_string(box.y+1)+";"+std::to_string(box.x+2)+"H";
        try {
            worker=std::thread([this,position,box,&percent]{
                std::unique_lock<std::mutex> guard(lock);
                unsigned frame=0; int previous=-1;
                while(!wake.wait_for(guard,std::chrono::milliseconds(125),[this]{return stopped;})){
                    std::string update=position+"\x1b[47;1;34m"+spinner[++frame%4];
                    const int value=percent.load(std::memory_order_relaxed);
                    if(value>=0 && value!=previous){
                        int width=box.width-4,fill=value*width/100;
                        update+="\x1b["+std::to_string(box.y+2)+";"+std::to_string(box.x+2)+"H\x1b[0;47;30m";
                        update+=std::string(fill,'#')+std::string(width-fill,' ');
                        update+="\x1b["+std::to_string(box.y+4)+";"+std::to_string(box.x+box.width-6)+"H";
                        update+=std::to_string(value)+"% ";
                        previous=value;
                    }
                    paint()<<update<<"\x1b[0m"<<std::flush;
                }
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
    }
};
}

static bool progressCancelled(bool immediate);

bool withActivity(const std::function<bool(const ProgressCallback&)>& operation,bool& cancelled){
    std::atomic<int> percent{-1};
    Activity activity(percent);
    cancelled=false;
    return operation([&](std::uint64_t done,std::uint64_t total){
        if(total)percent.store(int(100.0*done/total),std::memory_order_relaxed);
        cancelled=progressCancelled(false);
        return cancelled;
    });
}

bool progress(const std::string& title, const std::string& detail,
              size_t current, size_t total, const std::string& background, const std::string& cancelText,bool animated) {
    beginModal();
    const auto [boxWidth,x,y]=ProgressBox::layout(terminalSize());

    auto at=[](int row,int col){return "\x1b["+std::to_string(row)+";"+std::to_string(col)+"H";};
    const std::string line=borderStyle(background);
    const bool spin=animated && current<total;
    const int room=boxWidth-(spin?6:4);
    paint()<<at(y,x)<<dialogHeading(boxWidth,title)
           <<at(y+1,x)<<dialogBackground<<line<<"│ ";
    if(spin)paint()<<"\x1b[1;34m| ";
    paint()<<"\x1b[0;47;30m"<<pad(trimWidth(detail,room,false),room)<<line<<" │";
    int inner=std::max(1,boxWidth-4); size_t safeTotal=total?total:1; size_t done=std::min(current,safeTotal);
    int filled=(int)((done*inner)/safeTotal); if(filled>inner)filled=inner;
    std::string bar="["+std::string(filled,'#')+std::string(inner-filled,' ')+"]";
    paint()<<at(y+2,x)<<dialogBackground<<"\x1b[30m│"<<pad(bar,boxWidth-2)<<"│";
    paint()<<at(y+3,x)<<dialogBackground<<line<<"├"<<rule(boxWidth-2)<<"┤";
    std::string count=std::to_string(current)+" / "+std::to_string(total);
    const std::string cancelLabel="< "+cancelText+" >";
    cancelWidth=static_cast<int>(textWidth(cancelLabel));
    int cancelX=x+(boxWidth-cancelWidth)/2;
    paint()<<at(y+4,x)<<dialogBackground<<"\x1b[30m│"<<pad(count,boxWidth-2)<<"│"
             <<at(y+4,cancelX)<<"\x1b[44;93m"<<cancelLabel<<"\x1b[0m"
             <<at(y+5,x)<<dialogBackground<<line<<"└"<<rule(boxWidth-2)<<"┘\x1b[0m"<<std::flush;
    return !progressCancelled(true);
}

static bool progressCancelled(bool immediate){
    using Clock=std::chrono::steady_clock;
    static auto next=Clock::time_point{};
    auto now=Clock::now();
    if(!immediate && now<next)return false;
    next=now+std::chrono::milliseconds(40);
    auto hit=[](int x,int y){
        const auto box=ProgressBox::layout(terminalSize());

        const int left=box.x+(box.width-cancelWidth)/2;
        return y==box.y+4 && x>=left && x<left+cancelWidth;
    };
#ifdef _WIN32
    if(inputChanged){
        INPUT_RECORD event{};
        DWORD count=0;
        while(PeekConsoleInputW(inputHandle,&event,1,&count) && count){
            if(!ReadConsoleInputW(inputHandle,&event,1,&count) || !count)break;
            if(event.EventType==KEY_EVENT && event.Event.KeyEvent.bKeyDown){
                const auto key=event.Event.KeyEvent.wVirtualKeyCode;
                if(key==VK_ESCAPE || key==VK_F10)return true;
            }
            if(event.EventType==MOUSE_EVENT && event.Event.MouseEvent.dwEventFlags==0 &&
               (event.Event.MouseEvent.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)){
                auto pos=event.Event.MouseEvent.dwMousePosition;
                if(hit(pos.X+1,pos.Y+1))return true;
            }
        }
        return false;
    }
    if(!_kbhit())return false;
    int c=readKey();
#else
    if(!terminalInput.buffered() && !ready(0))return false;
    int c=terminalInput.next(readByte);
#endif
    if(c==27 || c==keyF10)return true;
    return c>=keyMouse && c<keyResize && hit((c-keyMouse)&4095,(c-keyMouse)>>12);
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

static int readEvent() {
#ifdef _WIN32
    if (inputChanged) {
        INPUT_RECORD record{};
        DWORD count = 0;
        for (;;) {
            if (!ReadConsoleInputW(inputHandle, &record, 1, &count)) break;
            if (record.EventType == WINDOW_BUFFER_SIZE_EVENT) return keyResize;
            if (record.EventType == KEY_EVENT && record.Event.KeyEvent.bKeyDown) {
                WORD v = record.Event.KeyEvent.wVirtualKeyCode;
                if ((record.Event.KeyEvent.dwControlKeyState & (LEFT_ALT_PRESSED|RIGHT_ALT_PRESSED)) && v==VK_F1) return keyAltF1;
                if ((record.Event.KeyEvent.dwControlKeyState & (LEFT_ALT_PRESSED|RIGHT_ALT_PRESSED)) && v==VK_F2) return keyAltF2;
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
            if (record.EventType == MOUSE_EVENT && record.Event.MouseEvent.dwEventFlags == 0 &&
                (record.Event.MouseEvent.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
                return keyMouse + ((record.Event.MouseEvent.dwMousePosition.Y + 1) << 12) +
                       record.Event.MouseEvent.dwMousePosition.X + 1;
            }
        }
    }
    int c = _getch();
    if (c == 0 || c == 224) return 1000 + _getch();
    return c;
#else

    const auto size = terminalSize();
    for (;;) {
        if (!terminalInput.buffered() && !ready(200)) {
            if (terminalSize() != size) return keyResize;
            continue;
        }
        const int event = terminalInput.next(readByte);
        if (event) return event;
    }
#endif
}

// The next event supersedes any previous dismissal, including nested dialogs.
static bool cancelled = false;
bool lastDialogCancelled() { return cancelled; }

int readKey() {
    const int event = readEvent();
    cancelled = event == 27;
    return event;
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
                const std::string& secondPrompt,const std::string& secondInitial) {
    beginModal();
    if (buttons.empty()) return {};
    const bool two=!secondPrompt.empty();
    const int actions=two?6:4;
    std::string first=initial,second=secondInitial;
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
        field(y+1,prompt,first,!editingSecond);
        if(two)field(y+3,secondPrompt,second,editingSecond);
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

int describedSelect(const std::string& title,const std::string& subtitle,
                    const std::vector<DescribedItem>& items,int initial,
                    const std::function<void()>& redraw){
    beginModal();
    const int count=int(items.size());
    if(!count)return -1;
    int current=std::clamp(initial,0,count-1),first=0,helpRows=0;
    std::pair<int,int> previous{};
    std::vector<std::vector<std::string>> descriptions;
    const std::string panel="\x1b[0;47;30m",help="\x1b[0;107;30m";
    for(;;){
        const auto size=terminalSize();
        const int box=std::min(58,size.first-2),inner=box-2,content=inner-2;
        if(size!=previous){
            redraw();
            previous=size;
            descriptions.clear();
            helpRows=2;
            for(const auto& item:items){
                descriptions.push_back(wrapDescription(item.description,content));
                helpRows=std::max(helpRows,int(descriptions.back().size()));
            }
        }
        const int visible=std::min(count,std::max(1,size.second-helpRows-4));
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
        for(int i=0;i<visible;++i)
            line(i+1,panel,items[first+i].label,first+i==current);
        paint()<<at(visible+1)<<panel<<"\x1b[90m└"<<rule(inner)<<"┘";
        paint()<<at(visible+2)<<dialogHeading(box,subtitle,help);
        const auto& lines=descriptions[current];
        for(int i=0;i<helpRows;++i)
            line(visible+3+i,help,i<int(lines.size())?lines[i]:"",false);
        paint()<<at(visible+3+helpRows)<<help<<"\x1b[90m└"<<rule(inner)<<"┘\x1b[0m"<<std::flush;
        const int c=readKey();
        if(c==27||c==keyF10)return -1;
        if(c==13)return current;
        if(c==keyUp||c==keyDown)current=menuStep(current,count,c==keyUp?-1:1);
        else if(c==keyHome||c==keyPageUp)current=0;
        else if(c==keyEnd||c==keyPageDown)current=count-1;
        else if(c>=keyMouse && c<keyResize){
            const int v=c-keyMouse,mx=v&4095,r=(v>>12)-y-1;
            if(mx>x && mx<x+box-1 && r>=0 && r<visible)current=first+r;
        }
    }
}

ChecksumChoice checksumDialog(const std::vector<std::string>& algorithms,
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
    int focus=List,option=0,first=0;
    std::pair<int,int> previous{};
    auto toggle=[&]{
        if(option==0){value.perFile=!value.perFile; if(value.perFile)value.perDirectory=false;}
        if(option==1){value.perDirectory=!value.perDirectory; if(value.perDirectory)value.perFile=false;}
        if(option==2)value.unixFormat=!value.unixFormat;
    };
    for(;;){
        const auto [width,height]=terminalSize();
        if(previous!=std::make_pair(width,height)){
            redraw();
            previous={width,height};
        }
        const int visible=std::min(count,height-10),rows=visible+9;
        first=std::clamp(first,std::max(0,value.algorithm-visible+1),std::min(value.algorithm,count-visible));
        const int box=std::min(56,width-2),inner=box-2,x=(width-box)/2+1,y=(height-rows)/2+1;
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
            auto label=(chosen?"(*) ":"( ) ")+algorithms[index];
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
               <<at(rows-1)<<frame<<"└"<<rule(inner)<<"┘\x1b[0m"<<std::flush;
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

int horizontalPair(const std::string& title, const std::string& left,
                   const std::string& right, int initial) {
    beginModal();
    int current=std::clamp(initial,0,1);
    const int preferred=std::max(40,2*int(std::max(textWidth(left),textWidth(right)))+11);
    for(;;){
        const auto [width,height]=terminalSize();
        const int cells=(std::min(width-4,preferred)-3)/2;
        const int box=2*cells+3;
        const int x=(width-box)/2+1,y=std::max(1,(height-3)/2+1);
        auto at=[&](int row){return "\x1b["+std::to_string(y+row)+";"+std::to_string(x)+"H";};
        auto option=[&](const std::string& name,int index){
            auto label=trimWidth(name,cells-2,false);
            int space=cells-int(textWidth(label));
            return std::string(index==current?dialogButtonSelected:dialogBackground)+
                   std::string(space/2,' ')+label+std::string(space-space/2,' ');
        };

        const auto border=std::string("\x1b[0m")+dialogBackground+borderStyle(dialogBackground);
        paint()<<at(0)<<dialogHeading(box,title)
               <<at(1)<<border<<"│"<<option(left,0)<<border<<"│"<<option(right,1)<<border<<"│"
               <<at(2)<<border<<"└"<<rule(cells)<<"┴"<<rule(cells)<<"┘\x1b[0m"<<std::flush;
        const int c=readKey();
        if(c==27||c==keyF10)return -1;
        if(c==13)return current;
        if(c==keyLeft||c==keyRight||c==keyUp||c==keyDown||c=='\t')current=1-current;
        if(c>=keyMouse && c<keyResize){
            const int mouse=c-keyMouse,col=(mouse&4095)-x;
            if((mouse>>12)==y+1 && col>0 && col<box-1 && col!=cells+1)
                return col<cells+1?0:1;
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
        if(c==keyLeft||c==keyRight||c==keyUp||c==keyDown)current=1-current;
    }
}

bool confirm(const std::string& title, const std::string& prompt,
             const std::string& yes, const std::string& no) {
    beginModal();
    return selectTwo(prompt,{yes,no},{},0,true,title)==0;
}

int select(const std::string& title, const std::vector<std::string>& items,
           const std::string& background, int initial,
           const std::vector<bool>& disabled, bool error, bool forceVertical) {
    beginModal();
    if (items.empty()) return -1;
    if (items.size()==2&&!forceVertical&&disabled.empty()) return selectTwo(title,items,background,initial,error);
    int current = std::clamp(initial, 0, static_cast<int>(items.size()) - 1);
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
                 <<(index==current?selectedStyle(background):(isDisabled(index)?"\x1b[41;90m":(error?"\x1b[41;97m":"\x1b[47;30m")))
                 <<pad(trimWidth(text,boxWidth-2,false),boxWidth-2)<<fill<<(error?"\x1b[97m":"\x1b[30m")<<"│";
    };
    auto drawAll=[&](){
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













