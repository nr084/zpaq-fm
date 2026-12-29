#include "file_times.h"
#include "copy_batch.h"
#include "archive_engine.h"
#include <iostream>
#include <map>
#include <cassert>
namespace libzpaq { void error(const char* msg){throw std::runtime_error(msg);} }
namespace a=zfm::archive;
namespace fs=std::filesystem;
using namespace zfm::times;
int main(int argc,char** argv)try{
    if(argc==3)return a::extract(argv[1],argv[2])?0:1;
    assert(!valid(19000229000000) && !valid(20241301235959) && !valid(20240431000000));
    assert(!valid(20241231240000) && !valid(20241101010160) && valid(20000229000000));
    fs::create_directories("tree/sub/empty");
    std::vector<a::Source> inputs;
    std::map<std::string,std::int64_t> expected;
    for(auto date:{19691231235959LL,19700101000000LL,20000229000000LL,20240310015959LL,20241103013000LL,20380119031408LL,21000301000000LL}){
        auto path="tree/sub/"+std::to_string(date);
        std::ofstream(path)<<date;
        expected[path]=date;
    }
    std::ofstream("tree/zero");
    expected["tree/zero"]=20231231235959LL;
    expected["tree/sub/empty"]=19991231010203LL;
    expected["tree/sub"]=20010203040506LL;
    expected["tree"]=20000101000000LL;
    for(auto& [path,date]:expected){
        restoreDate(path,date);assert(fileDate(path)==date);
        inputs.push_back({path,path});
    }
#ifdef _WIN32
    _putenv_s("TZ","PST8PDT");_tzset();
#else
    setenv("TZ","PST8PDT",1);tzset();
#endif
    a::Stats stats;
    assert(a::pack("test.zpaq",inputs,1,stats));
    auto length=fs::file_size("test.zpaq");
    a::Stats again;
    assert(a::pack("test.zpaq",inputs,1,again) && fs::file_size("test.zpaq")==length);
#ifdef _WIN32
    _putenv_s("TZ","JST-9");_tzset();
#else
    setenv("TZ","JST-9",1);tzset();
#endif
    assert(a::extract("test.zpaq","out"));
    for(auto& [path,date]:expected){
        auto actual=fileDate("out/"+path);
        if(actual!=date)std::cerr<<path<<" expected "<<date<<" got "<<actual<<"\n";
        assert(actual==date);
    }
    auto small="tree/sub/20000229000000";
    assert(a::extractSelected("test.zpaq","single",{small},"tree/sub/"));
    assert(fileDate("single/20000229000000")==20000229000000LL);
    assert(a::extractSelected("test.zpaq","masked",{small}));
    assert(fileDate("masked/tree/sub")==expected["tree/sub"] && fileDate("masked/tree")==expected["tree"]);
    assert(!fs::exists("masked/tree/sub/empty"));
    a::Options opts;opts.directoryDates=false;a::configure(opts);
    assert(a::extract("test.zpaq","off"));
    assert(fileDate("off/tree")!=expected["tree"] && fileDate("off/tree/zero")==expected["tree/zero"]);
    opts.directoryDates=true;a::configure(opts);
    restoreDate(small,20241027013000LL);
    a::setEngine("franz");
    assert(a::add("test.zpaq",small,1,small));
    assert(a::extractVersion("test.zpaq","v1",1) && fileDate(fs::path("v1")/small)==20000229000000LL);
    assert(a::extractVersion("test.zpaq","v2",2) && fileDate(fs::path("v2")/small)==20241027013000LL);
    std::ofstream("tree/fraction")<<"ms";
    auto fraction=read(fs::path("tree/fraction"));
#ifdef _WIN32
    fraction.modified.dwLowDateTime|=1;
#else
    fraction.tv_nsec=123456789;
#endif
    apply("tree/fraction",fraction);
    zfm::CopyBatch copy;
    auto stop=[](auto,auto){return false;};
    copy.add("tree","copy",stop);assert(copy.run(stop));
    for(auto& [path,date]:expected)assert(fileDate(path)==fileDate("copy"+path.substr(4)));
    assert(fs::last_write_time("tree/fraction")==fs::last_write_time("copy/fraction"));
#ifdef _WIN32
    auto created=read(fs::path("copy/fraction")).created;
    assert(CompareFileTime(&created,&fraction.created)==0);
#endif
    std::cout<<"Dates PASS: UTC, pre-epoch, 2038+, leap, tree, empty, mask, SetDirDates, snapshots, copy\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}