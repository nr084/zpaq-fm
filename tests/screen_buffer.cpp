#include "../src/screen_buffer.h"
#include <iostream>
#include <stdexcept>
using namespace zfm::console;
static std::pair<int,int> size{91,30};
static auto measure(){return size;}
int main(){
    std::ostringstream sink;
    ScreenBuffer buffer(sink,measure);
    std::ostream out(&buffer);
    auto send=[&](const std::string& data){
        sink.str("");
        out<<data<<std::flush;
        return sink.str();
    };
    const std::string row="\x1b[3;2H\x1b[47;30m│ Каталог │";
    if(send(row).empty()||!send(row).empty())throw std::runtime_error("identical frame");
    if(!send("\x1b[3;2H            "+row+"\x1b[3;13H ").empty()){
        // First write to the unused trailing cell is expected.
        if(!send("\x1b[3;2H            "+row+"\x1b[3;13H ").empty())throw std::runtime_error("intermediate clear");
    }
    const auto changed=send("\x1b[3;4H\x1b[47;93mК");
    if(changed.find("К")==std::string::npos||changed.find("аталог")!=std::string::npos)throw std::runtime_error("style diff");
    if(send("\x1b[3;4H\x1b[47;93mК").size())throw std::runtime_error("repeat");
    size={40,20};
    if(send(row).empty())throw std::runtime_error("resize");
    if(!send("\x1b[80;1Hout").empty())throw std::runtime_error("clip");
    std::cout<<"Frame checks passed\n";
}
