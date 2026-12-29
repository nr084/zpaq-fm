// Disposable QEMU guest init. Exercise the actual static CLI.
#include <unistd.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <cstdio>
#include <initializer_list>
#include <cstdlib>
static int run(const char* zone,const char* op,const char* path){
    pid_t pid=fork();
    if(pid<0)return 1;
    if(!pid){
        setenv("TZ",zone,1);
        execl("/zfm","zfm",op,"test.zpaq",path,(char*)nullptr);
        _exit(127);
    }
    int status=0;
    return waitpid(pid,&status,0)==pid?status:1;
}
int main(){
    if(getpid()!=1)return 77;
    mkdir("/tree",0755);mkdir("/tree/sub",0755);
    FILE* file=fopen("/tree/sub/example","wb");
    if(!file)return 1;
    fputs("file time",file);fclose(file);
    timespec stamp[]={{0,UTIME_OMIT},{1709251199,876500000}};
    for(const char* name: {"/tree/sub/example","/tree/sub","/tree"}){
        if(utimensat(AT_FDCWD,name,stamp,0))return 2;
    }
    int code=run("PST8PDT","--add","tree");
    if(!code)code=run("JST-9","--extract","out");
    for(const char* name:{"/out/tree/sub/example","/out/tree/sub","/out/tree"}){
        struct stat st{};
        if(stat(name,&st) || st.st_mtim.tv_sec!=1709251199 || st.st_mtim.tv_nsec)code=code?code:3;
    }
    printf("zfm time test %d\n",code);fflush(stdout);
    reboot(RB_POWER_OFF);
}