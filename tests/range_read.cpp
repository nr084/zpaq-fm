// Run in the independent comparison directory, see AUDIT-RANGE.ru.md.
#include "archive_engine.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace libzpaq{void error(const char* msg){throw std::runtime_error(msg);}}
namespace fs=std::filesystem;
using namespace zfm::archive;
static void check(bool result){if(!result)throw std::runtime_error("range test failed");}
static std::string read(const fs::path& p){
    std::ifstream in(p,std::ios::binary);
    check(bool(in));
    return {std::istreambuf_iterator<char>(in),{}};
}
int main(){
    using Clock=std::chrono::steady_clock;
    const auto dir=fs::path("range-test-"+std::to_string(Clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const auto archive=dir/"test.zpaq";
    for(auto source:{"neighbors.zpaq","packets.zpaq"}){
        fs::copy_file(source,archive,fs::copy_options::overwrite_existing);
        for(auto name:{"z.txt","y.txt","x.txt","w.txt"}){
            auto t=Clock::now();
            int progress=0;
            check(extractSelected(archive,dir,{name},"",[&](auto n,auto total){
                if(n && n<total)++progress;
                return false;
            }));
            std::cout<<source<<" "<<name<<" ms="<<std::chrono::duration<double,std::milli>(Clock::now()-t).count()<<" intermediate="<<progress<<std::endl;
            if(source==std::string("neighbors.zpaq"))check((name==std::string("z.txt"))==(progress>0));
            else check(progress==0);
            check(read(name)==read(dir/name));
        }
    }
    int calls=0;
    check(!extractSelected(archive,dir,{"z.txt"},"",[&](auto,auto){return ++calls==4;}));
    check(calls==4 && read(dir/"z.txt")==read("z.txt"));
    fs::copy_file("broken.zpaq",archive,fs::copy_options::overwrite_existing);
    bool rejected=false;
    try{extractSelected(archive,dir,{"z.txt"});}catch(const std::runtime_error& e){
        rejected=std::string(e.what()).find("checksum")!=std::string::npos;
    }
    check(rejected && read(dir/"z.txt")==read("z.txt"));
    for(auto& e:fs::directory_iterator(dir))check(e.path().filename().string().find(".zfm-")!=0);
    std::vector<Entry> list;
    const fs::path tree="../audit-linux/z0-2.zpaq";
    check(listDirectory(tree,"",list)&&list.size()==1&&list[0].name=="dataset/");
    check(listDirectory(tree,"dataset/small/",list)&&list.size()==70);
    check(listDirectory(tree,"dataset/missing/",list)&&list.empty());
    check(listDirectory("../audit-linux/zstream.zpaq","dataset/small/",list)&&list.size()==70);
    std::cout<<"cancel, checksum, replacement, subtree, stream OK\n";
}


