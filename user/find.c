#include "kernel/types.h"
#include "kernel/fs.h"
#include "kernel/stat.h"
#include "user/user.h"

// path: 目标搜索路径
// target: target file name
void find(char *path, char *target) {
  char buf[512];
  char *p;          // pointer of buf
  int fd;           // 文件描述符
  struct dirent de; // 目录项
  struct stat st;   // 文件状态
  if ((fd = open(path, 0))<0) {
    // fprintf第一个参数是文件描述符
    fprintf(2, "find: cannot open %s\n", path);
    return;
  }

  if (fstat(fd, &st) < 0) {
    fprintf(2, "find: canot stat %s\n", path);
    close(fd);
    return;
  }

  switch (st.type) {
  case T_FILE:
    // find the target file
    if (strcmp(path + strlen(path) - strlen(target), target) == 0) {
      printf("%s\n", path);
    }
    break;
  case T_DIR:
    // 检测路径长度是否超出缓冲区大小
    // strlen(path)现有路径字符串长度不含结尾'\0'，如dir/subdir
    // +1 预留一个位置给'/'
    // DIRSIZ 预留目录项文件名最大长度
    // +1 留给'\0'
    if (strlen(path) + 1 + DIRSIZ + 1 > sizeof buf) {
      printf("find: path too long\n");
      break;
    }
    strcpy(buf,path);
    p = buf+strlen(path);
    *p++='/';
    // 根据文件描述符fd读取目录数据,只处理读到完整目录项的情况
    while(read(fd,&de,sizeof(de))==sizeof(de)){
      if(de.inum==0){
        // 不处理空目录项
        continue;
      }
      memmove(p,de.name,DIRSIZ);//在搜索路径中拼接目录项对应的文件名
      p[DIRSIZ] = 0;//填充'\0'
      //获取目录项状态信息
      if(stat(buf,&st)<0){
        printf("find: cannot stat %s\n",buf);
        continue;
      }

      // .和..不进行递归查询，初始化时才会自动添加'\0'
      if(strcmp(buf+strlen(buf)-2,"/.")!=0&&strcmp(buf+strlen(buf)-3,"/..")!=0){
        find(buf,target);
      }
    }
    break;
  }
  close(fd);
}

int main(int agrc, char *agrv[]) {
  // find path filename
  if (agrc < 3) {
    exit(0); // 参数不足
  }
  char target[512];            // 512B的设置，是参考ls.c
  target[0] = '/';             // 为查找的文件添加‘/’开头
  strcpy(target + 1, agrv[2]); // 记录目标搜索文件名
  find(agrv[1], target);
  exit(0);
}