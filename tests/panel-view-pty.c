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
static void session(int width,const char *lang,const char *theme){
    struct winsize sz={.ws_row=30,.ws_col=width};
    int fd,status;
    pid_t p=forkpty(&fd,NULL,NULL,&sz);
    if(p<0)exit(1);
    if(!p){
        alarm(60);
        setenv("SSH_TTY","/dev/pts/0",1);
        setenv("ZPAQ_LANG",lang,1);
        setenv("ZPAQ_THEME",theme,1);
        execl("/zfm","zfm",NULL);
        _exit(88);
    }
    const char *seq[]={"","\033[F","\033[A","\033[<0;4;12M","\033[A","\033[<0;4;4M",
        "\033[A","\033[B","\t","\033[F","\t","\033[H","\033[6~","\033[5~","\033[21~"};
    for(int i=0;i<15;i++){
        struct pollfd f={fd,POLLIN,0};
        char data[65536];int used=0,n;
        write(fd,seq[i],strlen(seq[i]));
        while(poll(&f,1,used?130:1800)>0 && (n=read(fd,data+used,sizeof(data)-used))>0)used+=n;
        printf("@FRAME %d %s %d\n",width,lang,i);
        fwrite(data,1,used,stdout);
        printf("@END\n");
    }
    waitpid(p,&status,0);close(fd);
    printf("STATUS %d\n",status);
}
int main(){if(getpid()!=1)return 77;
    setbuf(stdout,NULL);
    mkdir("/proc",0755);mount("proc","/proc","proc",0,NULL);
    mount("devtmpfs","/dev","devtmpfs",0,NULL);
    mkdir("/dev/pts",0755);mount("devpts","/dev/pts","devpts",0,NULL);
    mkdir("/work",0755);
    if(mount("tmpfs","/work","tmpfs",0,"size=3000G"))return 1;
    chdir("/work");
    for(int i=0;i<80;i++){char name[32];sprintf(name,"file-%02d",i);fclose(fopen(name,"w"));}

    session(91,"ru","norton");session(100,"ru","green");session(160,"en","amber");session(40,"ru","mono");
    reboot(RB_POWER_OFF);
}
