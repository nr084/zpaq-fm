// Run as init in a disposable QEMU guest with /zfm, /source.zpaq and /list.sha1.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pty.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
static int cli(const char* arg,const char* file){
    pid_t p=fork();
    if(!p){execl("/zfm","zfm",arg,file,NULL);_exit(88);}
    int status;
    return waitpid(p,&status,0)==p?status:1;
}
static void capture(int fd,int ms){
    struct pollfd f={fd,POLLIN,0};char buf[65536];
    for(int left=ms;left>0;left-=10){
        usleep(10000);
        if(poll(&f,1,0)>0){
            int n=read(fd,buf,sizeof(buf));
            if(n<=0)break;
            fwrite(buf,1,n,stdout);
        }
    }
}
int main(){
    if(getpid()!=1)return 77;
    setbuf(stdout,NULL);
    mkdir("/proc",0755);mount("proc","/proc","proc",0,NULL);
    mount("devtmpfs","/dev","devtmpfs",0,NULL);
    mkdir("/dev/pts",0755);mount("devpts","/dev/pts","devpts",0,NULL);
    setenv("HOME","/",1);
    for(int copy=0;copy<2;++copy){
        setenv("ZPAQ_LANG",copy?"ru":"en",1);
        const char* dir=copy?"/copy":"/extract";
        mkdir(dir,0755);chdir(dir);
        if(copy){
            mkdir("batch",0755);mkdir("out",0755);
            for(int i=0;i<6000;i++){
                char name[64];sprintf(name,"batch/item-%d",i);
                FILE* f=fopen(name,"wb");fprintf(f,"file %d",i);fclose(f);
            }
        }else rename("/source.zpaq","source.zpaq");
        int fd,status;
        struct winsize sz={.ws_row=30,.ws_col=100};
        pid_t p=forkpty(&fd,NULL,NULL,&sz);
        if(!p){alarm(35);execl("/zfm","zfm",NULL);_exit(88);}
        const char *seq[]={"",copy?"\033[B5":"\033[B\033OS",copy?"/out\r":"\r",
            "\r","","\r","\033[<0;50;17M","","\033","\r",copy?"\t\r":"\033[<0;45;16M","\033[21~"};
        for(int i=0;i<12;i++){
            printf("\n@TEST %d %d\n",copy,i);
            write(fd,seq[i],strlen(seq[i]));
            capture(fd,i==0?550:i==10?700:i==2?100:(i==5||i==8)?90:250);
        }
        waitpid(p,&status,0);close(fd);
        printf("\nEXIT %d SOURCE %d\n",status,access(copy?"batch/item-1":"source.zpaq",F_OK));
    }
    reboot(RB_POWER_OFF);
}
