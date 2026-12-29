#pragma once
#include <string>
#include <string_view>

namespace zfm {
struct Palette {
    const char *id,*name;
    const char *panel,*text,*file,*archive,*checksum,*marked;
    const char *bar,*barText,*accent,*cursor,*cursorText,*status;
    const char *directory,*space;
};
inline constexpr Palette palettes[]={
    {"norton","Norton","blue","bright-white","bright-cyan","bright-yellow","bright-green","bright-yellow",
        "cyan","black","black","cyan","black","white","bright-white","bright-cyan"},
    {"green","Green","black","bright-green","bright-cyan","bright-yellow","bright-green","bright-yellow",
        "green","black","black","bright-green","black","green","bright-white","bright-green"},
    {"amber","Amber","black","bright-yellow","bright-cyan","bright-white","bright-green","bright-yellow",
        "yellow","black","black","bright-yellow","black","yellow","bright-white","bright-yellow"},
    {"mono","Mono","black","bright-white","white","bright-white","white","bright-white",
        "white","black","black","white","black","white","bright-white","white"}
};
inline int paletteIndex(std::string_view id){
    for(int i=0;i<int(sizeof(palettes)/sizeof(*palettes));++i)
        if(id==palettes[i].id)return i;
    return 0;
}
inline int ansiColor(std::string_view name){
    constexpr std::string_view names[]={"black","red","green","yellow","blue","magenta","cyan","white",
        "gray","bright-red","bright-green","bright-yellow","bright-blue","bright-magenta","bright-cyan","bright-white"};
    if(name=="dark-green")return 32;
    for(int i=0;i<16;++i)if(name==names[i])return i<8?30+i:90+i-8;
    return -1;
}
inline std::string style(std::string_view bg,std::string_view fg){
    int b=ansiColor(bg),f=ansiColor(fg);
    if(b<0)b=30;
    if(f<0 || f==b)f=(b==30 || b==34 || b==31 || b==35 || b==90)?97:30;
    return "\x1b[0;"+std::to_string(b+10)+";"+std::to_string(f)+"m";
}
}
