// Run in the generated benchmark directory with z.zpaq and f.zpaq.
// Both input archives contain first.txt, payload.bin and last.txt in
// three successive snapshots. Each small file occupies a separate block.
#include "archive_engine.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace fs=std::filesystem;
namespace libzpaq { void error(const char* msg){throw std::runtime_error(msg);} }
static void check(bool result){if(!result)throw std::runtime_error("Extraction regression");}
static std::string read(const fs::path& path){
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
int main(){
    using namespace zfm::archive;
    for(auto archive:{"z.zpaq","f.zpaq"}){
        auto dest=fs::path(std::string("check-")+archive);
        fs::create_directories(dest);
        std::ofstream(dest/"payload.bin")<<"keep";
        auto names=selectNames(archive,"",{"last.txt"});
        check(names.size()==1 && names[0]=="last.txt");
        std::uint64_t total=0;
        check(extractSelected(archive,dest,names,"",[&](auto,auto bytes){total=bytes;return false;}));
        check(total==fs::file_size("last.txt") && read(dest/"last.txt")==read("last.txt"));
        auto stop=[](auto done,auto){return done>=1024*1024;};
        check(!extractSelected(archive,dest,{"payload.bin"},"",stop));
        check(read(dest/"payload.bin")=="keep");
        for(auto& e:fs::directory_iterator(dest))check(e.path().filename().string().find(".zfm-")!=0);
        std::cout<<archive<<" selected bytes="<<total<<" cancel preserved output\n";
    }
    const fs::path sample="tree.zpaq";
    auto names=selectNames(sample,"dataset/",{"small"});
    check(names.size()==71);
    check(extractSelected(sample,"subtree",names,"dataset/"));
    check(!fs::exists("subtree/dataset") && !fs::exists("subtree/repeat.bin"));
    check(read("subtree/small/1.txt")=="snapshot two changed");
    for(int i=2;i<=70;++i)check(read(fs::path("subtree/small")/(std::to_string(i)+".txt"))=="shared fragment");
    std::cout<<"subtree OK\n";
}

