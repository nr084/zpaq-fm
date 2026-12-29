#ifdef _WIN32
#include <windows.h>
#include "../src/console_gui.h"
// Use a dedicated test console, never the launching terminal.
int main(){
    using namespace zfm::console;
    DWORD pids[4];
    if(GetConsoleProcessList(pids,4)!=1)return 77;
    initialize();
    const auto input=GetStdHandle(STD_INPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if(!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE),&info))return 78;
    FlushConsoleInputBuffer(input);
    INPUT_RECORD records[3]{};
    int i=0;
    for(int delta : {60,60,-240}){
        auto& r=records[i++];
        r.EventType=MOUSE_EVENT;
        auto& m=r.Event.MouseEvent;
        m.dwEventFlags=MOUSE_WHEELED;
        m.dwMousePosition={SHORT(info.srWindow.Left+9),SHORT(info.srWindow.Top+4)};
        m.dwButtonState=DWORD(WORD(delta))<<16;
    }
    DWORD n=0;
    if(!WriteConsoleInputW(input,records,3,&n)||n!=3)return 79;
    for(int step : {-1,2}){
        int code=idleKey(500);
        if(code!=WheelEvent{10,5,step}.encode())return 80;
    }
    restore();
    return 0;
}
#endif
