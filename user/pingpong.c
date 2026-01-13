#include "kernel/types.h"
#include "kernel/stat.h"
#include "user.h"

int main(int argc,char **argv){
    int p2c[2],c2p[2];//创建两个管道，p2c[1]是写端，p2c[0]是读端
    pipe(p2c);
    pipe(c2p);

    if(fork()!=0){ //父进程
        write(p2c[1],".",1);//为了防止读阻塞，写完后要及时close写端
        close(p2c[1]);
        
        char buf;
        read(c2p[0],&buf,1);
        printf("%d: received pong\n",getpid());
        wait(0);//等待子进程结束
    }
    else{ //子进程
        char buf;
        read(p2c[0],&buf,1);
        printf("%d: received ping\n",getpid());

        write(c2p[1],&buf,1);
        close(c2p[1]);
    }
    close(p2c[0]);
    close(c2p[0]);
    exit(0); 
}