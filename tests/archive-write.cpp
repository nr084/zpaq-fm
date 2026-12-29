// Standalone test, pass a fresh writable directory. Link with libzpaq.cpp.
#include "../src/archive_engine.cpp"
namespace libzpaq { void error(const char* msg){throw std::runtime_error(msg);} }
static void check(bool result){if(!result)throw std::runtime_error("archive write regression");}
static std::string readBytes(const fs::path& path){
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
int main(int argc,char** argv){
    using namespace zfm::archive;
    check(argc==2);
    fs::current_path(argv[1]);
    check(fs::is_empty("."));
    check(nextDate(20261229235959ULL)==20261230000000ULL);
    check(nextDate(20261231235959ULL)==20270101000000ULL);
    check(nextDate(20240228235959ULL)==20240229000000ULL);
    check(nextDate(21000228235959ULL)==21000301000000ULL);
    check(nextDate(20261229235960ULL)==20261230000000ULL);
    std::ofstream("first.txt")<<"first";
    std::ofstream("second.txt")<<"second";
    const fs::path archive="converted.zpaq";
    {
        SourceReader in("first.txt");
        FileWriter out(archive);
        libzpaq::compress(&in,&out,"1","first.txt","",true);
        check(out.finish());
    }
    const auto old=readBytes(archive);
#ifdef _WIN32
    HANDLE lock=CreateFileW(archive.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    check(lock!=INVALID_HANDLE_VALUE);
    check(!add(archive,"second.txt",1));
    CloseHandle(lock);
    check(readBytes(archive)==old);
    check(extract(archive,"preserved") && readBytes("preserved/first.txt")=="first");
#endif
    check(add(archive,"second.txt",1));
    check(verify(archive));
    check(extract(archive,"out"));
    check(readBytes("out/first.txt")=="first" && readBytes("out/second.txt")=="second");
    setEngine("franz");
    check(add(archive,"first.txt",1,"duplicate.txt"));
    check(verify(archive));
    check(add("new.zpaq","second.txt",1));
    check(verify("new.zpaq"));
    for(auto& file:fs::directory_iterator("."))
        check(file.path().filename().string().find(".zfm-stage-")!=0);
}
