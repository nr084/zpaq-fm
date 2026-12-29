#include "copy_batch.h"
#include <sys/reboot.h>
#include <unistd.h>
#include <cstdio>
#include <cassert>
int main(){
    if(getpid()!=1)return 77; // Only run as init inside the disposable QEMU guest.
    namespace fs=std::filesystem;
    fs::create_directories("/src/sub");
    fs::create_directories("/dst/sub");
    std::string bytes(10*1024*1024,'x');
    std::ofstream("/src/sub/test")<<bytes;
    std::ofstream("/dst/sub/test")<<"old";
    fs::create_symlink("test","/src/sub/link");
    zfm::CopyBatch copy;
    copy.add("/src","/dst",[](auto,auto){return false;});
    assert(!copy.run([](auto done,auto){return done>0;}));
    assert(fs::file_size("/dst/sub/test")==3);
    int chunks=0;
    assert(copy.run([&](auto n,auto total){
        assert(total==bytes.size());
        if(n && n<total)++chunks;
        return false;
    }));
    assert(chunks>=9);
    std::string actual;
    std::ifstream("/dst/sub/link")>>actual;
    assert(actual==bytes && fs::is_symlink("/dst/sub/link"));
    fs::create_symlink("other","/dst/sub/conflict");
    zfm::CopyBatch conflict;
    conflict.add("/src/sub/link","/dst/sub/conflict",[](auto,auto){return false;});
    bool blocked=false;
    try{conflict.run([](auto,auto){return false;});}
    catch(const fs::filesystem_error&){blocked=true;}
    assert(blocked && fs::read_symlink("/dst/sub/conflict")=="other");
    puts("LINUX COPY PASS");fflush(stdout);
    reboot(RB_POWER_OFF);
}