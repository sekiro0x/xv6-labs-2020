#include "kernel/types.h"
#include "kernel/stat.h"
#include "user.h"

void sifter(int pleft[2]) {
  int msg;
  // read data from left pipeline
  read(pleft[0], &msg, sizeof(int));
  if (msg == -1) {
    exit(0);
  }
  printf("prime %d\n", msg);
  // create a new right pipeline to link right child process
  int pright[2];
  pipe(pright);

  // current child create a new child process
  if (fork() == 0) {
    close(pright[1]); // close the writer
    close(pleft[0]);  // only need to close the pleft's reader, because father
                      // process had close the writer
    sifter(pright);
  } else {
    close(pright[0]); // close the reader
    int buf;
    while (read(pleft[0], &buf, sizeof(int)) && buf != -1) {
      // only the number no divisible by first number can send to right
      if (buf % msg != 0)
        write(pright[1], &buf, sizeof(int));
    }
    buf = -1;
    write(pright[1], &buf, sizeof(int));
    // close(pright[1]); //no need,exit() automatically close
    wait(0);
    exit(0);
  }
}

int main() {
  int input_pipe[2]; //创建主进程输入管道
  pipe(input_pipe);  //初始化管道

  if (fork() == 0) {
    close(input_pipe[1]); //关闭左侧管道写端
    sifter(input_pipe);
    exit(0);
  } else {
    //关闭读通道
    close(input_pipe[0]);
    // write 2 to 35 in input_pipe
    for (int i = 2; i <= 35; i++) {
      write(input_pipe[1], &i, sizeof(int));
    }
    int buf = -1; // write the end target
    write(input_pipe[1], &buf, sizeof(int));
  }
  wait(0);
  exit(0);
}