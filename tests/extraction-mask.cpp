// Run with tests/extraction-mask.ps1. Only console input is simulated.
#define main zfm_main
#include "../src/zpaqfm.cpp"
#undef main
#undef NDEBUG
#include <cassert>
#include <deque>
std::deque<int> keys;
namespace zfm::console { int syntheticEvent(); }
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
    std::cerr<<"Mask and archive extraction PASS\n";
}
