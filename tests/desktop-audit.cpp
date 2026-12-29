#include "../src/screen_buffer.h"
// Link with console_gui.cpp, archive_engine.cpp and libzpaq.cpp.
#define main zfm_main
#include "../src/zpaqfm.cpp"
#undef main
static void check(bool result){if(!result)throw std::runtime_error("desktop audit failed");}
static std::pair<int,int> sizeNow;
static std::pair<int,int> dims(){return sizeNow;}
int main(int argc,char** argv){
    check(argc==2);
    fs::current_path(argv[1]);
    check(fs::is_empty("."));
    fs::create_directories("src/sub");
    check(nestedTarget("src","src/sub/new"));
    check(nestedTarget("src","src/../src"));
    check(!nestedTarget("src","src2"));
    for(int w=40;w<=250;++w){
        FunctionBar layout{w};
        int x=1;
        for(int i=0;i<10;++i){
            for(int j=0;j<layout.cells(i);++j)check(layout.hit(x++)==i);
            if(i<9)check(layout.hit(x++)==-1);
        }
        check(x==w+1);
    }
    Panel p,q;
    p.cwd="Projects";q.cwd="Backup";
    p.items={{"..",true},{"Documents",true},{"Notes.txt",false,false,1270},{"photos.zpaq",false,false,163221},
             {"Checksums.sha1",false,false,112},{"data.csv",false,true,180},{"report.pdf",false,false,33211}};
    p.cursor=2;q.items=p.items;q.items[5].marked=false;
    Panel scrolled=p;scrolled.items.resize(100);scrolled.cursor=55;
    check(firstVisible(scrolled,10)==46);
    for(const auto& scheme:zfm::palettes){
        gSettings.theme=scheme.id;
        check(themeHighlight()!=themePanel());
        for(int width:{40,91,160}){
            for(const auto lang:{"ru","en"}){
                sizeNow={width,18};
                gSettings.lang=lang;
                std::ostringstream raw;
                zfm::console::ScreenBuffer buffer(raw,dims);
                auto& out=zfm::console::paint();
                auto old=out.rdbuf(&buffer);
                drawDesktop(p,q,0,width,18);
                out.flush();
                const auto snapshot=raw.str();
                check(!snapshot.empty());
                drawDesktop(p,q,0,width,18);
                out.flush();
                check(snapshot==raw.str());
                out.rdbuf(old);
                std::ofstream(std::string(scheme.id)+"-"+lang+"-"+std::to_string(width)+".ansi",std::ios::binary)<<snapshot;
            }
        }
    }
    gSettings.plugin["Color.HighlightForeground"]="black";
    gSettings.plugin["Color.HighlightBackground"]="black";
    check(themeHighlight()!="\x1b[0;40;30m");
    check(zfm::style("red","red")=="\x1b[0;41;97m");
    std::cerr<<"24 screen captures, hit testing and repaint passed\n";
}
