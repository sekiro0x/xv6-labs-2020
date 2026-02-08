#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "elf.h"

static int loadseg(pde_t *pgdir, uint64 addr, struct inode *ip, uint offset, uint sz);

// exec系统调用的功能：加载并执行ELF格式的可执行文件，
// 替换当前进程的内存映像，设置用户栈ustack和参数，切换到新页表
int
exec(char *path, char **argv)
{
  char *s, *last;
  int i, off;
  // ustack user stack
  uint64 argc, sz = 0, sp, ustack[MAXARG+1], stackbase;
  struct elfhdr elf;
  struct inode *ip;
  struct proghdr ph;
  pagetable_t pagetable = 0, oldpagetable;
  struct proc *p = myproc();

  // 开始文件系统操作
  begin_op();

  // 查找文件，返回inode
  if((ip = namei(path)) == 0){
    end_op();
    return -1;
  }
  // 加锁，防止并发访问
  ilock(ip);

  // Check ELF header
  //user_dst=0表示dst是内核地址
  //从文件读取ELF头部
  if(readi(ip, 0, (uint64)&elf, 0, sizeof(elf)) != sizeof(elf))
    goto bad;
  if(elf.magic != ELF_MAGIC)
    goto bad;

  if((pagetable = proc_pagetable(p)) == 0)
    goto bad;

  // Load program into memory.
  for(i=0, off=elf.phoff; i<elf.phnum; i++, off+=sizeof(ph)){
    // 读取ELF程序头
    if(readi(ip, 0, (uint64)&ph, off, sizeof(ph)) != sizeof(ph))
      goto bad;
    // 只加载特定类型的段，ELF_PROG_LOAD表示可加载段
    if(ph.type != ELF_PROG_LOAD)
      continue;
    // 检查内存大小是否大于文件大小，因为有对齐要求故ph.memsz >= ph.filesz
    if(ph.memsz < ph.filesz)
      goto bad;
    // 检查虚拟地址是否超出范围
    if(ph.vaddr + ph.memsz < ph.vaddr)
      goto bad;
    //==============lab3/task3===============
    if(ph.vaddr + ph.memsz >= PLIC)
      goto bad;
    // 分配内存页
    uint64 sz1;
    if((sz1 = uvmalloc(pagetable, sz, ph.vaddr + ph.memsz)) == 0)
      goto bad;
    sz = sz1;
    // 与上面的>PLIC等价
    // if(sz > PLIC)
    //   goto bad;
    if(ph.vaddr % PGSIZE != 0)
      goto bad;
    if(loadseg(pagetable, ph.vaddr, ip, ph.off, ph.filesz) < 0)
      goto bad;
  }
  iunlockput(ip);
  end_op();
  ip = 0;

  p = myproc();
  uint64 oldsz = p->sz;

  // Allocate two pages at the next page boundary.
  // Use the second as the user stack.
  sz = PGROUNDUP(sz);
  uint64 sz1;
  // 扩展进程内存，分配两个页，一个作为用户栈，一个作为参数栈
  if((sz1 = uvmalloc(pagetable, sz, sz + 2*PGSIZE)) == 0)
    goto bad;
  sz = sz1;
  // 将第一个页『保护页 guard page』设置为用户不可访问
  // TODO: 怎么布局和手册中的图描述不一样，手册中guard page 在stack的前「低->高」
  // 是因为这是用户空间页面的问题吗？
  // 这里的实现和408教材中的思路一致
  uvmclear(pagetable, sz-2*PGSIZE);
  
  // 设置用户栈指针sp，指向第二个页的末尾
  sp = sz;
  // 设置参数栈指针stackbase，指向第一个页的末尾
  stackbase = sp - PGSIZE;

  // Push argument strings, prepare rest of stack in ustack.
  for(argc = 0; argv[argc]; argc++) {
    if(argc >= MAXARG)
      goto bad;
    // 计算参数在栈中的位置，从高地址向低地址布局
    sp -= strlen(argv[argc]) + 1;
    // 以16字节对齐
    sp -= sp % 16; // riscv sp must be 16-byte aligned
    if(sp < stackbase)
      goto bad;
    // 从内核空间复制参数字符串到用户栈『因为是系统调用』
    if(copyout(pagetable, sp, argv[argc], strlen(argv[argc]) + 1) < 0)
      goto bad;
    // 将参数栈指针指向当前参数字符串的地址
    ustack[argc] = sp;
  }
  ustack[argc] = 0;

  // push the array of argv[] pointers.
  sp -= (argc+1) * sizeof(uint64);
  sp -= sp % 16;
  if(sp < stackbase)
    goto bad;
  if(copyout(pagetable, sp, (char *)ustack, (argc+1)*sizeof(uint64)) < 0)
    goto bad;

  // arguments to user main(argc, argv)
  // argc is returned via the system call return
  // value, which goes in a0.
  p->trapframe->a1 = sp;

  // Save program name for debugging.
  for(last=s=path; *s; s++)
    if(*s == '/')
      last = s+1;
  safestrcpy(p->name, last, sizeof(p->name));
  
  //==============lab3/task3===============
  // 释旧内核页表映射，但不选择释放物理空间，内核页面只管映射用户页面，进程的用户页对应物理页面有用户空间处理释放
  uvmunmap(p->axisz_kernel_pagetable, 0, PGROUNDUP(oldsz) / PGSIZE, 0);
  // 重新映射新的页面
  if (axisz_kvmcopy_mapping(p->axisz_kernel_pagetable, pagetable, 0, sz) != 0) {
    goto bad;
  }
  // Commit to the user image.
  oldpagetable = p->pagetable;
  p->pagetable = pagetable; //加载对应程序到进程并设置好新的页表后，就释放旧的页表『因为旧页表在allocproc中分配』
  p->sz = sz;
  p->trapframe->epc = elf.entry;  // initial program counter = main
  p->trapframe->sp = sp; // initial stack pointer
  proc_freepagetable(oldpagetable, oldsz);

  // 在exec返回之前打印页表
  if (p->pid == 1) {
    axisz_vmprint(p->pagetable);
  }
  return argc; // this ends up in a0, the first argument to main(argc, argv)

 bad:
  if(pagetable)
    proc_freepagetable(pagetable, sz);
  if(ip){
    iunlockput(ip);
    end_op();
  }
  return -1;
}

// Load a program segment into pagetable at virtual address va.
// va must be page-aligned
// and the pages from va to va+sz must already be mapped.
// Returns 0 on success, -1 on failure.
static int
loadseg(pagetable_t pagetable, uint64 va, struct inode *ip, uint offset, uint sz)
{
  uint i, n;
  uint64 pa;

  if((va % PGSIZE) != 0)
    panic("loadseg: va must be page aligned");

  for(i = 0; i < sz; i += PGSIZE){
    pa = walkaddr(pagetable, va + i);
    if(pa == 0)
      panic("loadseg: address should exist");
    if(sz - i < PGSIZE)
      n = sz - i;
    else
      n = PGSIZE;
    if(readi(ip, 0, (uint64)pa, offset+i, n) != n)
      return -1;
  }
  
  return 0;
}
