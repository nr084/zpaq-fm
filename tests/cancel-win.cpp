#ifdef _WIN32
#include <windows.h>
#include "../src/console_gui.h"
#include <thread>
#include <chrono>
#include <cstdlib>
using namespace zfm::console;
static void check(bool ok,int code){if(!ok)std::exit(code);}
static void inject(int key,int x=0,int y=0){
    INPUT_RECORD r{};
    if(key){
        r.EventType=KEY_EVENT;
        auto& k=r.Event.KeyEvent;
        k.bKeyDown=TRUE;k.wRepeatCount=1;k.wVirtualKeyCode=key;
        if(key==VK_RETURN||key==VK_ESCAPE||key==VK_TAB)k.uChar.UnicodeChar=key;
    }else{
        r.EventType=MOUSE_EVENT;
        auto& m=r.Event.MouseEvent;
        m.dwMousePosition={SHORT(x-1),SHORT(y-1)};
        m.dwButtonState=FROM_LEFT_1ST_BUTTON_PRESSED;
    }
    DWORD n=0;check(WriteConsoleInputW(GetStdHandle(STD_INPUT_HANDLE),&r,1,&n)&&n==1,70);
}
int main(){
    DWORD ids[4];check(GetConsoleProcessList(ids,4)==1,77);
    initialize();
    terminalSize();FlushConsoleInputBuffer(GetStdHandle(STD_INPUT_HANDLE));
    for(auto prompt:{CancelPrompt::Copy,CancelPrompt::Extract}){
        bool ru=prompt==CancelPrompt::Extract;
        check(progress("Transfer","file",0,1,"",ru?"Отмена":"Cancel",true,ru,prompt),71);
        bool cancelled=false;
        bool ok=withActivity([&](auto stop){
            const auto [w,h]=terminalSize();
            auto poll=[&](){std::this_thread::sleep_for(std::chrono::milliseconds(170));return stop(20,100);};
            auto answer=[&](int key){
                inject(key);
                std::thread second([=]{
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));
                    inject(key);
                });
                check(!poll(),72);
                second.join();
            };
            answer(VK_RETURN);
            answer(VK_ESCAPE);
            inject(0,w/2,(h-6)/2+5);inject(VK_RETURN);check(!poll(),74);
            inject(VK_F10);inject(VK_TAB);inject(VK_RETURN);
            check(poll(),75);
            return false;
        },cancelled);
        check(!ok && cancelled,76);
    }
    restore();
}
#endif
