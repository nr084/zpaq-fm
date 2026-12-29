// Standalone test of Console GUI frame geometry.
#include "../src/console_gui.cpp"
#include <cassert>
static std::string plain(const std::string& ansi){
    std::string text;
    for(size_t i=0;i<ansi.size();++i){
        if(ansi[i]=='\x1b'){i=ansi.find('m',i);assert(i!=std::string::npos);}
        else text+=ansi[i];
    }
    return text;
}
int main(){
    using namespace zfm::console;
    int cases=0;
    for(int width=20;width<=120;++width)
        for(bool divider:{false,true})
            for(const std::string title:{"Создание контрольных сумм","Имя","Compression level","О программе","Описание метода","Ошибка","A",""}){
                const auto row=plain(dialogHeading(width,title,dialogBackground,false,divider));
                assert(textWidth(row)==size_t(width));
                assert(row.find(divider?"├─":"┌─")==0);
                assert(row.substr(row.size()-6)==(divider?"─┤":"─┐"));
                if(!title.empty()){
                    auto first=row.find(' '),last=row.rfind(' ');
                    assert(first<last);
                    auto left=textWidth(row.substr(0,first)),right=textWidth(row.substr(last+1));
                    assert(right==left || right==left+1);
                    const auto label=row.substr(first+1,last-first-1);
                    if(textWidth(title)<=size_t(width-6))assert(label==title);
                    else assert(label.substr(label.size()-3)=="…");
                }
                ++cases;
            }
    std::cout<<cases<<" heading checks passed\n";
}
