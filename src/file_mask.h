#pragma once
#include <string_view>
#include <string>
#include <vector>

namespace zfm {
class FileMask {
    std::vector<std::string> patterns;

    // Consume a complete UTF-8 character for '?' and star backtracking.
    static unsigned next(std::string_view s,size_t& pos){
        unsigned c=static_cast<unsigned char>(s[pos++]);
        if(c>=0xc2 && c<=0xf4){
            int extra=c<0xe0?1:c<0xf0?2:3;
            c&=0x7f>>(extra+1);
            while(extra-- && pos<s.size() && (s[pos]&0xc0)==0x80)
                c=(c<<6)|(s[pos++]&63);
        }
        if((c>='A'&&c<='Z') || (c>=0x410&&c<=0x42f))return c+32;
        return c==0x401?0x451:c;
    }
public:
    static bool match(std::string_view name,std::string_view pattern){
        size_t i=0,j=0,star=pattern.npos,retry=0;
        while(i<name.size()){
            if(j<pattern.size() && pattern[j]=='*'){
                star=++j;
                retry=i;
                continue;
            }
            if(j<pattern.size()){
                const auto c=next(name,i);
                if(pattern[j]=='?'){++j;continue;}
                if(next(pattern,j)==c)continue;
            }
            if(star==pattern.npos || retry==name.size())return false;
            next(name,retry);
            i=retry;
            j=star;
        }
        while(j<pattern.size() && pattern[j]=='*')++j;
        return j==pattern.size();
    }

    explicit FileMask(std::string_view input){
        while(!input.empty()){
            auto split=input.find(';');
            auto p=input.substr(0,split);
            while(!p.empty() && p.front()==' ')p.remove_prefix(1);
            while(!p.empty() && p.back()==' ')p.remove_suffix(1);
            if(p=="*" || p=="*.*"){patterns.clear();return;}
            if(!p.empty())patterns.emplace_back(p);
            if(split==input.npos)break;
            input.remove_prefix(split+1);
        }
    }
    bool all()const{return patterns.empty();}
    bool includes(std::string_view path)const{
        if(all())return true;
        const auto sep=path.find_last_of("/\\");
        if(sep!=path.npos)path.remove_prefix(sep+1);
        if(path.empty())return false;
        for(const auto& p:patterns)if(match(path,p))return true;
        return false;
    }
};
}

