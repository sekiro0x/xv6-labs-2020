#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fs.h"

char *fmtname(char *path) {
  //+1 for null terminator
  static char buf[DIRSIZ + 1];
  char *p;

  // Find first character after last slash.
  for(p=path+strlen(path); p >= path && *p != '/'; p--)
    ;
  p++;

  // Return blank-padded name.
  if (strlen(p) >= DIRSIZ)
    return p;
  memmove(buf, p, strlen(p));
  memset(buf + strlen(p), ' ', DIRSIZ - strlen(p));
  return buf;
}

void ls(char *path) {
  char buf[512], *p;
  int fd;
  struct dirent de;// directory entry
  struct stat st; // file status

  if ((fd = open(path, 0)) < 0) {
    fprintf(2, "ls: cannot open %s\n", path);
    return;
  }

  if (fstat(fd, &st) < 0) {
    fprintf(2, "ls: cannot stat %s\n", path);
    close(fd);
    return;
  }

  switch (st.type) {
  case T_FILE:
    printf("%s %d %d %l\n", fmtname(path), st.type, st.ino, st.size);
    break;

  case T_DIR:
    if(strlen(path) + 1 + DIRSIZ + 1 > sizeof buf){
      printf("ls: path too long\n");
      break;
    }
    strcpy(buf, path);
    p = buf+strlen(buf);
    *p++ = '/';
    //循环读取每个目录项
    while(read(fd, &de, sizeof(de)) == sizeof(de)){
      //跳过空目录项，inum为0表示该目录项未使用
      if(de.inum == 0)
        continue;
      //将目录项的名字复制到buf中
      memmove(p, de.name, DIRSIZ);
      p[DIRSIZ] = 0; // 添加字符串结束符
      //获取该目录项的文件状态信息 
      if(stat(buf, &st) < 0){
        printf("ls: cannot stat %s\n", buf);
        continue;
      }
      printf("%s %d %d %d\n", fmtname(buf), st.type, st.ino, st.size);
    }
    break;
  }
  close(fd);
}

int main(int argc, char *argv[]) {
  // argc: argument count including program name
  // argv: argument vector, array of strings

  if (argc < 2) {
    ls(".");
    exit(0);
  }
  for (int i = 1; i < argc; i++)
    ls(argv[i]);
  exit(0);
}
