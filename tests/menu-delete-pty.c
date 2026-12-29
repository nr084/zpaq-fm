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
static void session(int width,const char *lang){
    mkdir(lang,0755);chdir(lang);mkdir("folder",0755);mkdir("next",0755);
    for(int i=0;i<8;i++){char name[32];sprintf(name,"file-%02d",i);fclose(fopen(name,"w"));}
    struct winsize sz={.ws_row=30,.ws_col=width};
    int fd,status;
    pid_t p=forkpty(&fd,NULL,NULL,&sz);
    if(p<0)exit(1);
    if(!p){
        alarm(60);
        setenv("SSH_TTY","/dev/pts/0",1);
        setenv("ZPAQ_LANG",lang,1);
        if(width==40)setenv("COLORTERM","truecolor",1);
        if(width==160){setenv("COLORTERM","24bit",1);setenv("ZPAQ_THEME","amber",1);}
        execl("/zfm","zfm",NULL);
        _exit(88);
    }
    const char *seq[]={"","\033[<0;26;1M","\033[<0;31;5M","\033[<0;31;13M","\033","\033",
        "\033[B","\033[19~\r","\033[B","\033[19~\r","\033[F","\033[19~\r",
        "\033[H\033[B \033[B ","\033[19~\r","\033[21~"};
    for(int i=0;i<15;i++){
        struct pollfd f={fd,POLLIN,0};
        char data[65536];int used=0,n;
        write(fd,seq[i],strlen(seq[i]));
        while(poll(&f,1,used?130:1800)>0 && (n=read(fd,data+used,sizeof(data)-used))>0)used+=n;
        printf("@FRAME %d %s %d\n",width,lang,i);
        fwrite(data,1,used,stdout);
        printf("@END\n");
    }
    waitpid(p,&status,0);close(fd);if(!access("folder",F_OK)||!access("file-00",F_OK)||!access("file-07",F_OK))puts("DELETE FAILED");
    printf("STATUS %d\n",status);
}
int main(){if(getpid()!=1)return 77;
    setbuf(stdout,NULL);
    mkdir("/proc",0755);mount("proc","/proc","proc",0,NULL);
    mount("devtmpfs","/dev","devtmpfs",0,NULL);
    mkdir("/dev/pts",0755);mount("devpts","/dev/pts","devpts",0,NULL);
    mkdir("/work",0755);chdir("/work");

    session(200,"ru");session(210,"en");session(220,"ru");
    reboot(RB_POWER_OFF);
}
