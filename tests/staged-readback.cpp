// Run from a fresh test directory.
#include "archive_engine.h"
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <cassert>
namespace fs=std::filesystem;
namespace libzpaq{void error(const char* msg){throw std::runtime_error(msg);}}
int main(int argc,char** argv){
    using namespace zfm::archive;
    Options settings;settings.verifyWritten=true;configure(settings);
    if(argc==3)return extract(argv[1],argv[2])?0:1;
    std::ofstream("sample")<<"expected";
    std::ofstream("other")<<"second";
    Stats stats;
    assert(pack("case.zpaq",{{"sample","sample"},{"other","other"}},1,stats));
    fs::create_directory("out");
    for(int test=0;test<3;++test){
        std::ofstream("out/sample")<<"original";
        bool injected=false,rejected=false;
        try{
            auto callback=[&](uint64_t done,uint64_t total){
                if(!injected && total && done==total/2){
                    for(auto& d:fs::directory_iterator("out")){
                        if(!d.is_directory() || d.path().filename().string().find(".zfm-")!=0)continue;
                        // The first half-complete event precedes close. Wait for the next one.
                        static int hits=0;
                        if(++hits<2)return false;
                        hits=0;injected=true;
                        if(test==2)return true;
                        auto p=d.path()/"0";
                        if(test==0)fs::resize_file(p,1);
                        else std::fstream(p,std::ios::in|std::ios::out|std::ios::binary).put('!');
                    }
                }
                return false;
            };
            rejected=!extract("case.zpaq","out",callback);
        }catch(std::exception& e){std::cout<<e.what()<<"\n";rejected=true;}
        std::string text;std::ifstream("out/sample")>>text;
        assert(injected && rejected && text=="original" && !fs::exists("out/other"));
    }
    assert(extractSelected("case.zpaq","single",{"sample"}));
    assert(extract("case.zpaq","out"));
    std::cout<<"staged truncation, changed byte, cancellation, retry PASS\n";
}