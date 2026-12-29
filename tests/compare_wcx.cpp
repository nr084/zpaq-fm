#include <windows.h>
#include "archive_engine.h"
#include <chrono>
#include <iostream>
#include <fstream>
#include <stdexcept>
namespace libzpaq{void error(const char* msg){throw std::runtime_error(msg);}}
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
struct OpenData{const wchar_t* name;int mode=1,result=0;void* comment=nullptr;int capacity=0,length=0,state=0;};
static int WINAPI progress(wchar_t*,int){return 1;}
static double elapsed(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
std::string readFile(fs::path p){std::ifstream s(p,std::ios::binary);if(!s)throw std::runtime_error("missing output");return {std::istreambuf_iterator<char>(s),{}};}
int main(int argc,char** argv){
 if(argc<3)return 1;
 auto archive=fs::absolute(argv[1]);
 auto dll=LoadLibraryW(L".\\zpaq.wcx64");
 if(!dll)return 2;
 auto open=(HANDLE(WINAPI*)(OpenData*))GetProcAddress(dll,"OpenArchiveW");
 auto header=(int(WINAPI*)(HANDLE,void*))GetProcAddress(dll,"ReadHeaderExW");
 auto process=(int(WINAPI*)(HANDLE,int,const wchar_t*,const wchar_t*))GetProcAddress(dll,"ProcessFileW");
 auto close=(int(WINAPI*)(HANDLE))GetProcAddress(dll,"CloseArchive");
 auto callback=(void(WINAPI*)(HANDLE,decltype(&progress)))GetProcAddress(dll,"SetProcessDataProcW");
 auto start=Clock::now();
 std::vector<zfm::archive::Entry> entries;
 if(!zfm::archive::listEntries(archive,entries))return 3;
 std::cout<<"list "<<elapsed(start)<<" entries "<<entries.size()<<"\n";
 for(int i=0;i<8;i++){
    auto dir=fs::absolute("run-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(i));
    fs::create_directories(dir);
    auto dest=dir/"WCX.out";
    OpenData data{archive.c_str()};
    start=Clock::now();
    auto h=open(&data); if(!h)return 4;
    callback(h,progress);
    wchar_t entry[4096]{};
    bool found=false;
    int code;
    while(!(code=header(h,entry))){
        auto name=fs::path(entry+1024).generic_u8string();
        bool hit=name==argv[2];found|=hit;
        if(process(h,hit?2:0,nullptr,hit?dest.c_str():nullptr))return 5;
    }
    double enumerate=elapsed(start);
    start=Clock::now();
    if(close(h)||!found||code!=10)return 6;
    double wcx=elapsed(start);
    start=Clock::now();
    auto names=zfm::archive::selectNames(archive,"",{argv[2]});
    double lookup=elapsed(start);
    start=Clock::now();
    uint64_t bytes=0;
    if(!zfm::archive::extractSelected(archive,dir,names,"",[&](auto n,auto){bytes=n;return false;}))return 7;
    double fm=elapsed(start);
    if(readFile(dest)!=readFile(dir/argv[2]))return 8;
    std::cout<<enumerate<<" "<<wcx<<" "<<lookup<<" "<<fm<<" "<<bytes<<std::endl;
 }
}
