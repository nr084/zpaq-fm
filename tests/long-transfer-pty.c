// Run as init in a disposable QEMU guest with /zfm, /source.zpaq and /list.sha1.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pty.h>
#include <poll.h>
#include <signal.h>
#include <termios.h>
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
    setenv("HOME","/",1);setenv("ZPAQ_LANG","en",1);
    if(cli("--set","VerifyWritten=1"))return 1;
    mkdir("/work",0755);chdir("/work");rename("/source.zpaq","source.zpaq");
    int fd,status;
    struct winsize sz={.ws_row=30,.ws_col=100};
    pid_t p=forkpty(&fd,NULL,NULL,&sz);
    if(!p){alarm(170);setenv("SSH_TTY","/dev/pts/0",1);execl("/zfm","zfm",NULL);_exit(88);}
    capture(fd,450);
    write(fd,"\033[B\033OS",6);capture(fd,280);
    write(fd,"\r",1);capture(fd,280);
    // Simulate an SSH terminal that has reset its input mode during a long operation.
    struct termios mode;
    tcgetattr(fd,&mode);mode.c_lflag|=ICANON;tcsetattr(fd,TCSANOW,&mode);
    // Hold the job for over one minute to exercise the periodic repaint deadline.
    kill(p,SIGSTOP);sleep(62);kill(p,SIGCONT);
    puts("RESUME");capture(fd,350);
    for(int i=0;i<3;i++){
        sz.ws_col=(int[]){60,135,80}[i];
        sz.ws_row=(int[]){18,36,24}[i];
        printf("\nRESIZE %d\n",sz.ws_col);
        ioctl(fd,TIOCSWINSZ,&sz);capture(fd,450);
    }
    for(int i=0;i<150 && access("data/part9.bin",F_OK);++i)capture(fd,500);
    capture(fd,400);
    tcgetattr(fd,&mode);printf("\nCANONICAL %d\n",!!(mode.c_lflag&ICANON));
    write(fd,"\t\033[B\033OP",7);capture(fd,550);
    write(fd,"\033",1);capture(fd,400);
    rename("/list.sha1","list.sha");
    FILE *f=fopen("bad.sha","w");fputs("not a list",f);fclose(f);
    f=fopen("huge.sha","w");ftruncate(fileno(f),2097153);fclose(f);
    puts("OPEN MASK");
    write(fd,"\033v",2);capture(fd,350);
    write(fd,"*.sha\r",6);capture(fd,12000);
    write(fd,"\033OQ",3);capture(fd,350);
    write(fd,"\033",1);capture(fd,450);
    write(fd,"\033[21~",5);capture(fd,300);
    waitpid(p,&status,0);

    printf("\nEXIT %d SHA1 %d\n",status,cli("--checksum-verify","list.sha"));
    reboot(RB_POWER_OFF);
}