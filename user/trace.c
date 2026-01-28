#include "kernel/param.h"
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"


int main(int argc, char *argv[]) {
  int i;
  // 存放被跟踪的系统调用的命令和该命令所需参数 
  char *nargv[MAXARG];

  // trace 32 grep hello README
  // argv[0] = trace
  // argv[1] = 32
  // argv[2] = grep
  // argv[3] = hello
  // argv[4] = README
  if (argc < 3 || (argv[1][0] < '0' || argv[1][0] > '9')) {
    fprintf(2, "Usage: %s mask command\n", argv[0]);
    exit(1);
  }

  if (trace(atoi(argv[1])) < 0) {
    fprintf(2, "%s: trace failed\n", argv[0]);
    exit(1);
  }

  for (i = 2; i < argc && i < MAXARG; i++) {
    nargv[i - 2] = argv[i];
  }
  // exec 的参数是包含命令和该命令所需参数的数组
  // exec 是调用fork，在子进程中执行命令
  exec(nargv[0], nargv);
  exit(0);
}
