#include "../src/terminal_input.h"
#include <cassert>
#include <iostream>

using namespace zfm::console;
int main() {
    int cases = 0;
    auto check = [&](std::string_view bytes, std::initializer_list<int> events, int delay = 0, bool remote=false, bool vt52=false) {
        TerminalInput input(remote,vt52);
        auto read = [&](int timeout) -> int {
            if (timeout >= 0 && (bytes.empty() || delay > timeout)) {
                assert(timeout <= (remote?350:80));
                delay = 0;
                return -1;
            }
            assert(!bytes.empty());
            int byte = static_cast<unsigned char>(bytes.front());
            bytes.remove_prefix(1);
            return byte;
        };
        for (int expected : events) assert(input.next(read) == expected);
        assert(bytes.empty() && !input.buffered());
        ++cases;
    };
    check("\033", {27});
    check("\033[<64;4;8M\033[<65;77;15M", {WheelEvent{4,8,-1}.encode(),WheelEvent{77,15,1}.encode()},80,true);
    check("\033[<64;1;2m\033[<65;0;1M\033[<66;4;8M\033[<65;5;4096M",{0,0,0,0});
    for(int step : {-31,-2,-1,1,2,31}){
        auto code=WheelEvent{4095,4095,step}.encode();
        auto event=WheelEvent::decode(code);
        assert(WheelEvent::isWheel(code) && event.x==4095 && event.y==4095 && event.steps==step);
    }
    check("\033\033", {27,27});
    check("\033h\033V\033H\033v",{keyAltH,keyAltV,keyAltH,keyAltV},80,true);
    check("\033h",{27,'h'},80);
    check("\033x", {27,'x'});
    check("\033\033[A", {27,keyUp});
    check("\033[A", {keyUp}, 30);
    check("\033[A", {27,'[','A'}, 60);
    check("\033[20~\033\033[21~", {1067,27,keyF10});
    check("\033OP\033OQ\033OD", {keyF1,keyF1+1,keyLeft});
    check("\033[[E", {keyF1+4});
    check("\033[1;2B\033[1;3P", {keyShiftDown,keyAltF1});
    check("\033[", {0});
    check("\033O", {0});
    check("\033[1;\033", {0,27});
    check("\033[<0;4;8M\033[<0;4;8m", {keyMouse+(8<<12)+4,0});
    check("\033[<0;99999999;1M\033", {0,27});
    check("\033[?1234h\033", {0,27});
    check("\033\xd0\xaf", {27,unicodeBase+0x42f});
    check("\xd0\033", {0,27});
    check("\n\x7f", {13,8});
    check("\003\034\032\023\021", {27,28,26,19,17});
    check("\033[5~\033[6~", {keyPageUp,keyPageDown});
    check("\033[H\033[F\033OH\033OF", {keyHome,keyEnd,keyHome,keyEnd});
    check("\033[1~\033[4~\033[7~\033[8~", {keyHome,keyEnd,keyHome,keyEnd});
    check("\033[2~\033[Z\033OM", {keyInsert,9,13});
    check("\033[11~\033[12~\033[13~\033[14~\033[15~", {1059,1060,1061,1062,1063});
    check("\033[17~\033[18~\033[19~\033[20~\033[21~", {1064,1065,1066,1067,1068});
    check("\033[21;2~\033[19;5~\033[1;4R", {0,0,0});
    check("\033[1;3Q\033[12;3~\033[11;3~", {keyAltF2,keyAltF2,keyAltF1});
    check("\033[1;2A\033[B\033[C\033[D", {keyShiftUp,keyDown,keyRight,keyLeft});
    check("\033[3~\033[23~\033[24~", {0,0,0});
    // All ten keys across PuTTY terminal modes. Delay every byte to
    // exercise fragmented delivery instead of testing complete strings only.
    for(int i=0;i<10;++i){
        std::string number="\033["+std::to_string(i<5?11+i:12+i)+"~";
        std::string ss3=std::string("\033O")+char('P'+i);
        check(number,{keyF1+i},120,true);
        check(ss3,{keyF1+i},120,true);
        check(std::string("\033[")+char('M'+i),{keyF1+i},120,true);
        check(std::string("\033")+char('P'+i),{keyF1+i},120,true,true);
        check(i<4?ss3:number,{keyF1+i},120,true);
        check(i<5?std::string("\033[[")+char('A'+i):number,{keyF1+i},120,true);
    }
    check("\033W",{27,'W'},0,true);
    check("\23315~\217P",{1063,1059},120,true);
    std::cout << cases << " input cases passed\n";
}
