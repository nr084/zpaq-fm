#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <sstream>
#include <string_view>
#include <vector>

namespace zfm::console {

// Compose the GUI's absolute-position writes before touching the terminal.
// Only the GUI uses this stream. CLI output and terminal mode changes bypass it.
class ScreenBuffer final : public std::stringbuf {
    struct Style {
        int fg=39,bg=49;
        bool bold=false;
        bool operator==(const Style& other)const{
            return fg==other.fg && bg==other.bg && bold==other.bold;
        }
        std::string ansi()const{
            if(fg>=0x1000000){
                return "\x1b[0;"+std::to_string(bg)+(bold?";1":"")+";38;2;"+
                    std::to_string((fg>>16)&255)+";"+std::to_string((fg>>8)&255)+";"+std::to_string(fg&255)+"m";
            }
            return std::string("\x1b[0;")+(bold?"1;":"")+
                (fg>=256?"38;5;"+std::to_string(fg-256):std::to_string(fg))+
                ";"+std::to_string(bg)+"m";
        }
    };
    struct Cell {
        char bytes[4]{};
        unsigned length=0;
        Style style;
        bool operator==(const Cell& other)const{
            return style==other.style && std::string_view(bytes,length)==std::string_view(other.bytes,other.length);
        }
    };
    struct Row {
        std::vector<Cell> front,back;
        int first=0,last=0;
        void put(int col,const Cell& cell){
            if(col>=int(back.size()))back.resize(col+1);
            back[col]=cell;
            first=last?std::min(first,col):col;
            last=std::max(last,col+1);
        }
    };
    std::vector<Row> rows;
    std::ostream& output;
    std::pair<int,int> size{};
    std::pair<int,int> (*measure)();

    static int number(std::string_view& args){
        int value=0;
        const auto sep=args.find(';');
        auto part=args.substr(0,sep);
        if(!part.empty())std::from_chars(part.data(),part.data()+part.size(),value);
        args.remove_prefix(sep==args.npos?args.size():sep+1);
        return value;
    }
    static void color(Style& style,std::string_view args){
        do {
            int code=number(args);
            if(!code)style={};
            else if(code==1)style.bold=true;
            else if(code==22)style.bold=false;
            else if(code==38){
                const int mode=number(args);
                if(mode==5)style.fg=256+std::clamp(number(args),0,255);
                else if(mode==2){
                    int color=1;
                    for(int i=0;i<3;++i)color=color*256+std::clamp(number(args),0,255);
                    style.fg=color;
                }
            }
            else if((code>=30&&code<=37)||code==39||(code>=90&&code<=97))style.fg=code;
            else if((code>=40&&code<=47)||code==49||(code>=100&&code<=107))style.bg=code;
        }while(!args.empty());
    }
    // The drawing API emits only CUP and SGR. Never pass through control bytes
    // from a displayed string as raw terminal commands.
    void compose(std::string_view text){
        int x=0,y=0;
        Style style;
        for(size_t i=0;i<text.size();){
            if(text[i]=='\x1b' && i+1<text.size() && text[i+1]=='['){
                const auto end=text.find_first_not_of("0123456789;",i+2);
                if(end==text.npos)break;
                auto args=text.substr(i+2,end-i-2);
                if(text[end]=='H'){
                    y=std::max(1,number(args))-1;
                    x=std::max(1,number(args))-1;
                }else if(text[end]=='m')color(style,args);
                i=end+1;
                continue;
            }
            unsigned char c=text[i++];
            if(c<32 || c==127)continue;
            Cell cell;
            cell.style=style;
            cell.bytes[cell.length++]=char(c);
            while(i<text.size() && cell.length<4 && (text[i]&0xc0)==0x80)
                cell.bytes[cell.length++]=text[i++];
            if(x<size.first && y<size.second)rows[y].put(x++,cell);
        }
    }
    std::string changes(){
        std::string result;
        Style active;
        bool styled=false;
        for(int y=0;y<int(rows.size());++y){
            auto& row=rows[y];
            if(!row.last)continue;
            row.front.resize(row.back.size());
            bool adjacent=false;
            for(int x=row.first;x<row.last;++x){
                auto& cell=row.back[x];
                if(row.front[x]==cell){adjacent=false;continue;}
                if(!adjacent)result+="\x1b["+std::to_string(y+1)+";"+std::to_string(x+1)+"H";
                if(!styled || !(cell.style==active)){
                    active=cell.style;
                    result+=active.ansi();
                    styled=true;
                }
                result.append(cell.bytes,cell.length);
                row.front[x]=cell;
                adjacent=true;
            }
            row.first=row.last=0;
        }
        return result;
    }
    int sync()override{
        const auto bounds=measure();
        if(bounds!=size){rows.clear();size=bounds;rows.resize(size.second);}
        compose(str());
        str({});
        auto patch=changes();
        if(!patch.empty()){
            output<<("\x1b[?2026h"+patch+"\x1b[0m\x1b[?2026l")<<std::flush;
        }
        return output?0:-1;
    }
public:
    ScreenBuffer(std::ostream& destination,std::pair<int,int> (*dimensions)())
        :output(destination),measure(dimensions){}
    void invalidate(){size={};rows.clear();str({});}
};
}
