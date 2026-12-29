#include "archive_engine.h"
#include <iostream>
#include <chrono>
#include <stdexcept>
namespace libzpaq { void error(const char* msg){throw std::runtime_error(msg);} }
int main(int argc,char** argv){
    using clock=std::chrono::steady_clock;
    auto begin=clock::now();
    std::vector<zfm::archive::Entry> entries;
    if(argc<4 || !zfm::archive::listEntries(argv[1],entries))return 2;
    auto start=clock::now();
    bool ok=zfm::archive::extractSelected(argv[1],argv[2],{argv[3]});
    auto end=clock::now();
    std::cout<<argv[1]<<" "<<argv[3]<<" list_ms="<<std::chrono::duration<double,std::milli>(start-begin).count()
             <<" extract_ms="<<std::chrono::duration<double,std::milli>(end-start).count()<<" ok="<<ok<<"\n";
    return ok?0:1;
}
