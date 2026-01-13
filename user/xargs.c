#include "kernel/types.h"
#include "kernel/fs.h"
#include "kernel/stat.h"
#include "user/user.h"

void run(char *program, char *args[]) {
  if (fork() == 0) {
    // 注意点：就像此处的main函数一样，args[0]也必须存的是program的程序名
    exec(program, args);
    exit(0);
  }
  return;
}

int main(int argc, char *argv[]) {
  //测试程序的内容如下：
  /* 
  mkdir a
  echo hello > a/b
  mkdir c
  echo hello > c/b
  echo hello > b
  find . b | xargs grep hello
  要点：理解该条语句，先执行find . b命令，然后将其输出传给grep作为参数执行
  参数的传递是通过stdin传递的
  故argv=["xargs","grep","hello"],argv[0]永远都是本程序名
  */
  char buf[2048]; // 缓存从stdin传给本程序的参数
  char *p = buf, *last_p = buf;
  char *argsbuf[128]; //缓存本程序要用的参数
  char **args = argsbuf;

  // 将命令的参数缓存到argsbuf中
  // argv[1] == "grep"
  // 为什么从1开始：请看run函数的注释
  for (int i = 1; i < argc; i++) {
    *args = argv[i];
    args++;
  }
  char **pa = args;
  //从标准输入读入数据，存储在缓冲区buf中
  // 0: 标准输入stdin
  // 1: 标准输出stdout
  // 2: 标准错误stderr
  // 前一个命令find . b通过stdin传给本程序
  // 命令拼接argsbuf = grep hello previous_output
  while (read(0, p, 1) != 0) {
    if (*p == ' ' || *p == '\n') {
      // 将空格和换行符替换为字符串结束符\0
      *p = '\0';
      //记录下一个参数的起始位置
      *(pa++) = last_p;
      last_p = p + 1; //下一个参数的开头指针

      // 每当遇到换行符\n,表示一组参数读取完毕，调用run函数执行程序
      if (*p == '\n') {
        *pa = 0; //设置字符串结束符\0
        run(argv[1], argsbuf);
        pa = args; //重新设置指针
      }
    }
    p++;
  }

  // 如果最后一行不是空行，同样的逻辑再处理一次,因为最后一行没有\n
  // pa!=args表示最后一行有参数
  if (pa != args) {
    *pa = 0; // 0可以同时表示NULL和\0
    *(pa++) = last_p;
    *pa = 0;
    run(argv[1], argsbuf);
  }

  //等待所有子进程结束
  while (wait(0) != -1)
    ;
  exit(0);
}