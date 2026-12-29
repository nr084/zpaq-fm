#include <thread>
#include "../src/transfer_rate.h"
// Run with tests/extraction-mask.ps1. Only console input is simulated.
#define main zfm_main
#include "../src/zpaqfm.cpp"
#undef main
#undef NDEBUG
#include <cassert>
#include <deque>
std::deque<int> keys;
namespace zfm::console { int syntheticEvent(); int testWidth=91; }
int zfm::console::syntheticEvent(){assert(!keys.empty());int c=keys.front();keys.pop_front();return c;}
void maskKeys(std::string pattern){
    keys={9};for(auto ch:pattern)keys.push_back(ch);keys.push_back(13);
}
int main(int argc,char** argv){
    using zfm::FileMask;
    assert(FileMask("*.TXT; *.log").includes("sub\\more/a.txt"));
    assert(FileMask("Ё?.TXT").includes("sub/ёж.txt"));
    assert(!FileMask("?.txt").includes("ёж.txt"));
    assert(FileMask("*.*").includes("README") && FileMask("").includes("empty/"));
    assert(!FileMask("*.jpg").includes("images.jpg/"));
    assert(FileMask("a*b?x").includes("aaaabbbbxx"));
    fs::path root=fs::absolute(argv[1]),src=root/"data",a=root/"a.zpaq",b=root/"b.zpaq";
    auto add=[&](auto archive,std::string name){
        std::ofstream(src,std::ios::binary)<<name;
        assert(zfm::archive::add(archive,src,1,name));
    };
    add(a,"sub/a.TXT"); add(a,"sub/док.pdf");add(a,"skip/no.bin");add(a,"root.txt");
    zfm::archive::setEngine("franz");
    add(b,"deep/a.log");add(b,"deep/b.bin");
    Panel p,q;p.cwd=root;p.items={{"a.zpaq",false,true},{"b.zpaq",false,true}};
    q.cwd=root/"out";
    maskKeys("*.txt;*.log");unpackSelection(p,q);
    auto check=[&](fs::path f,std::string expected){
        std::ifstream in(f,std::ios::binary);assert(in);std::string value;std::getline(in,value);assert(value==expected);
    };
    check(q.cwd/"sub/a.TXT","sub/a.TXT");check(q.cwd/"deep/a.log","deep/a.log");
    check(q.cwd/"root.txt","root.txt");
    assert(!fs::exists(q.cwd/"skip") && !fs::exists(q.cwd/"deep/b.bin") && !fs::exists(q.cwd/fs::u8path("sub/док.pdf")));
    q.cwd=root/"none";maskKeys("*.xyz");keys.push_back(13);unpackSelection(p,q);
    assert(keys.empty() && !fs::exists(q.cwd));
    p.archive=true;p.archivePath=a;p.archivePrefix="sub/";p.items={{"..",true}};
    q.cwd=root/"inside";maskKeys("???.pdf");extractPanel(p,q,true);
    check(q.cwd/fs::u8path("док.pdf"),"sub/док.pdf");assert(!fs::exists(q.cwd/"a.TXT"));
    q.cwd=root/"all";maskKeys("*.bin");unpackSelection(p,q);
    check(q.cwd/"skip/no.bin","skip/no.bin");assert(!fs::exists(q.cwd/"sub"));
    q.cwd=root/"cancel";keys={9,'*',27};unpackSelection(p,q);assert(!fs::exists(q.cwd));
    p.archivePrefix.clear();p.items.clear();
    p.archivePath=root/"batch.zpaq";q.cwd=root/"sixteen";
    for(int i=0;i<16;++i){
        auto name="part"+std::to_string(i)+".dat";
        add(p.archivePath,name);
        p.items.push_back({name,false,true});
    }
    std::ostringstream frames;
    auto old=std::cout.rdbuf(frames.rdbuf());
    maskKeys("");extractPanel(p,q,true);
    for(const auto& item:p.items)check(q.cwd/item.name,item.name);
    assert(frames.str().find("Files: 16")!=std::string::npos || frames.str().find("Файлов: 16")!=std::string::npos);
    assert(frames.str().find("0 / 1")==std::string::npos);
    bool cancelled=false;
    for(int width:{40,91}){
        zfm::console::testWidth=width;
        frames.str("");
        assert(showProgress("Extract","16 files",0,1,themePanel(),true));
        assert(zfm::console::withActivity([](auto stop){
            if(stop(3ULL<<30,100ULL<<30))return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            return true;
        },cancelled));
        assert(!cancelled);
        const auto text=frames.str();
        assert(text.find("0 / 1")==std::string::npos);
        assert(text.find("GiB/s")!=std::string::npos || text.find("ГБ/с")!=std::string::npos);
        assert(text.find("3.0 GiB")!=std::string::npos && text.find("3%")!=std::string::npos);
        assert((text.find(" / 100.0 GiB")!=std::string::npos)==(width>40));
    }
    std::cout.rdbuf(old);
    using namespace zfm::console;
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::time_point{};
    TransferRate speed(start);
    for(int tick=1;tick<=8;++tick)
        assert(speed.sample(tick*131072,start+std::chrono::milliseconds(125*tick))==1048576);
    for(int tick=9;tick<=16;++tick)
        assert(speed.sample(1048576,start+std::chrono::milliseconds(125*tick))==(16-tick)*131072);
    assert(speedText(512*1024,true)=="512 КБ/с");
    assert(speedText(1572864,true)=="1,5 МБ/с");
    assert(speedText(1073741824,false)=="1.0 GiB/s");
    assert(speedText(0,true)=="0 Б/с");
    auto from=root/"source",to=root/"target";
    fs::create_directories(from/"sub");
    fs::create_directories(to/"sub");
    const auto big=from/"sub/big",dest=to/"sub/big";
    std::string data(8*1024*1024,'z');
    std::ofstream(big,std::ios::binary)<<data;
    std::ofstream(dest)<<"old";
    std::ofstream(from/"empty");
    zfm::CopyBatch batch;
    batch.add(from,to,[](auto,auto){return false;});
    assert(!batch.run([](auto done,auto){return done>0;}));
    check(dest,"old");
    std::uint64_t last=0;
    assert(batch.run([&](auto n,auto total){
        assert(n>=last && n<=total && total==data.size());last=n;return false;
    }));
    assert(last==data.size() && fs::file_size(to/"empty")==0);
    check(dest,data);
    for(const auto& f:fs::recursive_directory_iterator(to))assert(f.path().filename().string().find(".zfm-stage-")!=0);
    std::cerr<<"Speed, copy, overwrite and cancellation PASS\n";
    std::cerr<<"16 files and simulated 3/100 GiB, widths 40/91 PASS\n";
    std::cerr<<"Mask and archive extraction PASS\n";
}
