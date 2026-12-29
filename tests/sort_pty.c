#include <stdio.h>
#include <utime.h>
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
    const char *sort="\033[20~\033[B\033[B\r";
    char mouse[128],ok[64];
    int x=(width-32)/2+1;
    snprintf(mouse,sizeof(mouse),"\033[<0;%d;13M\033[<0;%d;16M\033[<0;%d;16M",x+5,x+6,x+6);
    snprintf(ok,sizeof(ok),"\033[<0;%d;18M",x+8);
    const char *seq[]={"","\033[B"," ",sort,width==91?"\033[H\033[B ":width==40?mouse:"\t","\r","\t",sort,"\033[F",width==40?ok:"\r","\t",sort,"\033[H ","\033","\033[21~"};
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
int main(){
    setbuf(stdout,NULL);
    mkdir("/proc",0755);mount("proc","/proc","proc",0,NULL);
    mount("devtmpfs","/dev","devtmpfs",0,NULL);
    mkdir("/dev/pts",0755);mount("devpts","/dev/pts","devpts",0,NULL);
    mkdir("/work",0755);chdir("/work");
    FILE *ini=fopen("/zfm.ini","w");
    fputs("SortOrder=name\nSortReverse=1\n",ini);fclose(ini);
    int sizes[]={3,1,2},dates[]={2,3,1};
    for(int i=0;i<3;i++){
        char name[]={97+i,0};
        FILE* file=fopen(name,"w");fwrite("abc",1,sizes[i],file);fclose(file);
        struct utimbuf t={1700000000,1700000000+dates[i]*300};utime(name,&t);
    }
    session(91,"ru");session(40,"ru");session(160,"en");
    reboot(RB_POWER_OFF);
}

