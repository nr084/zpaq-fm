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
#include <assert.h>
int main(){
    if(getpid()!=1)return 77;
    setbuf(stdout,NULL);
    mkdir("/proc",0755);mount("proc","/proc","proc",0,NULL);
    mount("devtmpfs","/dev","devtmpfs",0,NULL);
    mkdir("/dev/pts",0755);mount("devpts","/dev/pts","devpts",0,NULL);
    mkdir("/work",0755);chdir("/work");
    FILE *f=fopen("Checksums.sha1","w");
    const char* text="da39a3ee5e6b4b0d3255bfef95601890afd80709 *empty\ninvalid\n";
    fputs(text,f);fclose(f);
    fclose(fopen("empty","w"));
    f=fopen("large","w");ftruncate(fileno(f),128*1024*1024);fclose(f);
    struct winsize sz={.ws_row=30,.ws_col=91};
    int fd,status;
    pid_t p=forkpty(&fd,NULL,NULL,&sz);
    if(!p){
        alarm(30);setenv("ZPAQ_LANG","en",1);
        execl("/zfm","zfm",NULL);_exit(88);
    }
    const char* seq[]={"","\033[B\033v","\033OQ","\033","\033[F\033h","\r","\r","\r","\033","\033[21~"};
    for(int i=0;i<10;i++){
        struct pollfd poller={fd,POLLIN,0};char buf[65536];int n;
        write(fd,seq[i],strlen(seq[i]));
        printf("@FRAME 91 en %d\n",i);
        for(int j=0;j<(i==7?7:20);++j){
            if(poll(&poller,1,j?160:1200)<=0 || (n=read(fd,buf,sizeof(buf)))<=0)break;
            fwrite(buf,1,n,stdout);
        }
        printf("@END\n");
    }
    waitpid(p,&status,0);
    f=fopen("Checksums.sha1","r");char buf[256]={0};fread(buf,1,255,f);fclose(f);
    printf("STATUS %d ORIGINAL %d\n",status,!strcmp(buf,text));
    reboot(RB_POWER_OFF);
}