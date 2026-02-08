#include "param.h"
#include "types.h"
#include "memlayout.h"
#include "elf.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"

/*
 * the kernel's page table.
 */
// uint64类型的页表指针
pagetable_t kernel_pagetable;

// 内核代码结束地址，由kernel.ld设置
extern char etext[];  // kernel.ld sets this to end of kernel code.

// 蹦床页，用于 trap 进入和退出用户空间
extern char trampoline[]; // trampoline.S

/*
 * create a direct-map page table for the kernel.
 * 只有内核页表才是与物理地址直接映射x==x
 */
void kvminit() {
  // 分配一页内存作为页表，根页表
  kernel_pagetable = axisz_kvinit_newpgtbl();

  // CLINT只在内核启动时需要使用，故进程的内核页面不需要该映射
  // perm为 PTE_R | PTE_W，即读写权限
  // 映射 CLINT 到物理地址 CLINT，大小为 0x10000
  kvmmap(kernel_pagetable, CLINT, CLINT, 0x10000, PTE_R | PTE_W);
}

//=============================lab3 task2==============================
// 为每个进程分配一个内核级别页表，并处理号相关映射
pagetable_t axisz_kvinit_newpgtbl() {
  pagetable_t pgtbl = (pagetable_t) kalloc(); // 分配内核根页表
   // 清空页表，将所有 PTE（page table entry） 设为 0
  memset(pgtbl,0,PGSIZE);
  axisz_kvmap_map_pgtbl(pgtbl);
  return pgtbl;
}

void axisz_kvmap_map_pgtbl(pagetable_t pgtbl){
  // uart registers
  // perm为 PTE_R | PTE_W，即读写权限
  // 映射 UART0 到物理地址 UART0，大小为 PGSIZE
  kvmmap(pgtbl,UART0, UART0, PGSIZE, PTE_R | PTE_W);

  // virtio mmio disk interface
  kvmmap(pgtbl,VIRTIO0, VIRTIO0, PGSIZE, PTE_R | PTE_W);

  
  // PLIC
  kvmmap(pgtbl, PLIC, PLIC, 0x400000, PTE_R | PTE_W);

  // map kernel text executable and read-only.
  // 映射内核代码，从 KERNBASE 开始，大小为 etext-KERNBASE，etext 为内核代码结束地址
  kvmmap(pgtbl, KERNBASE, KERNBASE, (uint64)etext-KERNBASE, PTE_R | PTE_X);

  // map kernel data and the physical RAM we'll make use of.
  // 映射内核数据，从 etext 开始，大小为 PHYSTOP-etext
  kvmmap(pgtbl, (uint64)etext, (uint64)etext, PHYSTOP-(uint64)etext, PTE_R | PTE_W);

  // map the trampoline for trap entry/exit to
  // the highest virtual address in the kernel.
  // 映射蹦床页，用于 trap 进入和退出用户空间
  // 映射地址 TRAMPOLINE，大小为 PGSIZE，权限为 PTE_R | PTE_X
  kvmmap(pgtbl, TRAMPOLINE, (uint64)trampoline, PGSIZE, PTE_R | PTE_X);

}


//递归释放内核页面的页表所占用的物理页面空间，但是不释放叶子页『即存放数据的页面』
void axisz_free_kernelpgtbl(pagetable_t pagetable) {
  for (int i = 0; i < 512; i++) {
    pte_t pte = pagetable[i];
    uint64 child = PTE2PA(pte);
    if ((pte & PTE_V) && (pte & (PTE_R | PTE_W | PTE_X)) == 0) {
      axisz_free_kernelpgtbl((pagetable_t)child); // 递归释放页表
      pagetable[i] = 0;
    }
  }
  kfree((void *)pagetable); // 释放当级页表所占用的空间
}

// Switch h/w page table register to the kernel's page table,
// and enable paging.
void
kvminithart()
{
  // 设置 satp 寄存器为 kernel_pagetable 的页表地址
  w_satp(MAKE_SATP(kernel_pagetable));
  // 刷新 TLB，使新的页表生效
  sfence_vma();
}

// Return the address of the PTE in page table pagetable
// that corresponds to virtual address va.  If alloc!=0,
// create any required page-table pages.
//
// The risc-v Sv39 scheme has three levels of page-table
// pages. A page-table page contains 512 64-bit PTEs.
// A 64-bit virtual address is split into five fields:
//   39..63 -- must be zero.
//   30..38 -- 9 bits of level-2 index.
//   21..29 -- 9 bits of level-1 index.
//   12..20 -- 9 bits of level-0 index.
//    0..11 -- 12 bits of byte offset within the page.
pte_t *
walk(pagetable_t pagetable, uint64 va, int alloc)
{
  // 检查 va 是否超出最大虚拟地址范围
  if(va >= MAXVA)
    panic("walk");

  // 遍历页表层级，从高层页表到低层页表,根页表为最高层
  // 每次获取 va 在当前层级的索引，检查 PTE 是否有效
  // 如果有效，将页表地址更新为 PTE 指向的物理地址
  // 如果无效，根据 alloc 是否为 1 来决定是否分配新的页表页
  // 如果 alloc 为 0，直接返回 0 表示未映射
  // 如果 alloc 为 1，尝试分配新的页表页，失败则返回 0 
  for(int level = 2; level > 0; level--) {
    // PX(level, va) 计算 va 在当前层级的索引，即计算 va 在对应层级页表中对应的页表项索引
    pte_t *pte = &pagetable[PX(level, va)];
    // 如果 PTE 有效（PTE_V 位为 1），则将页表地址更新为 PTE 指向的物理地址
    if(*pte & PTE_V) {
      // 得到 PTE 指向的物理地址
      pagetable = (pagetable_t)PTE2PA(*pte);
    } else {
      // 缺页，需要分配新的页表页
      if(!alloc || (pagetable = (pde_t*)kalloc()) == 0)
        return 0;
      memset(pagetable, 0, PGSIZE);
      // 设置页表项，在页表项填入对应页框号和设置页表项的有效位 
      *pte = PA2PTE(pagetable) | PTE_V;
    }
  }
  // 获取最后一层页表的页表项
  return &pagetable[PX(0, va)];
}

// Look up a virtual address, return the physical address,
// or 0 if not mapped.
// Can only be used to look up user pages.
uint64
walkaddr(pagetable_t pagetable, uint64 va)
{
  // 接收参数为根页表指针和虚拟地址 va
  // 返回 va 对应的物理地址，如果未映射则返回 0
  pte_t *pte;
  uint64 pa; // 物理地址

  if(va >= MAXVA)
    return 0;

  pte = walk(pagetable, va, 0);
  if(pte == 0)
    return 0;
  if((*pte & PTE_V) == 0)
    return 0;
  if((*pte & PTE_U) == 0) //PTE_U 位为 0 表示用户不能访问
    return 0;
  pa = PTE2PA(*pte);
  return pa;
}

// add a mapping to the kernel page table.
// only used when booting.
// does not flush TLB or enable paging.
void
kvmmap(pagetable_t pagetable,uint64 va, uint64 pa, uint64 sz, int perm)
{
  // lab3/task2 添加参数pagetable用于可以给进程的内核页也可以使用映射
  if(mappages(pagetable, va, sz, pa, perm) != 0)
    panic("kvmmap");
}

// translate a kernel virtual address to
// a physical address. only needed for
// addresses on the stack.
// assumes va is page aligned.
// 内核中的虚拟地址转换为物理地址
uint64
kvmpa(pagetable_t pagetable, uint64 va)
{
  uint64 off = va % PGSIZE; // 偏移量，va 对 PGSIZE 取模得到
  pte_t *pte;
  uint64 pa;
  
  // 调用 walk 函数获取 va 对应的页表项 pte
  pte = walk(pagetable, va, 0);
  if(pte == 0)
    panic("kvmpa");
  if((*pte & PTE_V) == 0)
    panic("kvmpa");
  // 从页表项中提取物理地址，并加上偏移量 off
  pa = PTE2PA(*pte);
  // 页框物理地址加上偏移量 off 得到 va 对应的物理地址
  return pa+off;
}

// Create PTEs for virtual addresses starting at va that refer to
// physical addresses starting at pa. va and size might not
// be page-aligned. Returns 0 on success, -1 if walk() couldn't
// allocate a needed page-table page.
// 通用内存映射函数，支持跨页映射和非页对齐地址范围
int
mappages(pagetable_t pagetable, uint64 va, uint64 size, uint64 pa, int perm)
{
  uint64 a, last; // a 为映射的起始地址，last 为映射的结束地址
  pte_t *pte;

  // 对 va 和 va + size - 1 进行向下取整，得到映射的起始地址 a 和结束地址 last
  // 确保映射的地址范围是页对齐的
  a = PGROUNDDOWN(va);
  last = PGROUNDDOWN(va + size - 1);
  for(;;){
    // allocate a page-table page if necessary.
    if((pte = walk(pagetable, a, 1)) == 0)
      return -1;
    // 页表项已存在，表示已经映射
    if(*pte & PTE_V)
      panic("remap");
    // 设置页表项，在页表项填入对应页框号和设置页表项的有效位以及权限位
    *pte = PA2PTE(pa) | perm | PTE_V;
    // 如果处理到最后一页，表示映射完成
    if(a == last)
      break;
    // 虚拟页和物理页地址分别增加 PGSIZE，处理下一页
    // TODO：疑问：分页这里为什么能保证物理地址连续？
    // 回答：因为分页是按页大小对齐的，所以物理地址也会按页大小对齐
    // 所以物理地址连续的前提是虚拟地址连续？
    a += PGSIZE;
    pa += PGSIZE;
  }
  return 0;
}

// Remove npages of mappings starting from va. va must be
// page-aligned. The mappings must exist.
// Optionally free the physical memory.
// 用于解除虚拟地址到物理地址的映射，同时可选是否释放物理内存
void
uvmunmap(pagetable_t pagetable, uint64 va, uint64 npages, int do_free)
{
  uint64 a;
  pte_t *pte;

  // 检查 va 是否为页对齐地址
  if((va % PGSIZE) != 0)
    panic("uvmunmap: not aligned");

  for(a = va; a < va + npages*PGSIZE; a += PGSIZE){
    if((pte = walk(pagetable, a, 0)) == 0)
      panic("uvmunmap: walk");
    if((*pte & PTE_V) == 0)
      panic("uvmunmap: not mapped");
    if(PTE_FLAGS(*pte) == PTE_V) // 若只有有效位,说明不是叶子表项，即不指向数据页，故不能解除映射
      panic("uvmunmap: not a leaf");
    if(do_free){
      uint64 pa = PTE2PA(*pte);
      kfree((void*)pa);
    }
    *pte = 0; /// 清除页表项
  }
}

// create an empty user page table.
// returns 0 if out of memory.
// 创建一个空的用户页表，用于新进程内存初始化
pagetable_t
uvmcreate()
{
  pagetable_t pagetable;
  // 返回的是页表的物理地址指针
  pagetable = (pagetable_t) kalloc();
  if(pagetable == 0)
    return 0;
  memset(pagetable, 0, PGSIZE);
  return pagetable;
}

// Load the user initcode into address 0 of pagetable,
// for the very first process.
// sz must be less than a page.
// 初始化第一个用户进程的页表，将 initcode 加载到地址 0
void
uvminit(pagetable_t pagetable, uchar *src, uint sz)
{
  char *mem;

  if(sz >= PGSIZE)
    panic("inituvm: more than a page");
  mem = kalloc();
  memset(mem, 0, PGSIZE);
  mappages(pagetable, 0, PGSIZE, (uint64)mem, PTE_W|PTE_R|PTE_X|PTE_U);
  // 将 initcode 复制到 mem 中
  memmove(mem, src, sz);
}

// Allocate PTEs and physical memory to grow process from oldsz to
// newsz, which need not be page aligned.  Returns new size or 0 on error.
// 用于动态扩展进程的内存空间，支持跨页映射和非页对齐地址范围
uint64
uvmalloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz)
{
  char *mem;
  uint64 a;

  if(newsz < oldsz)
    return oldsz;

  // 向上取整
  oldsz = PGROUNDUP(oldsz);
  for(a = oldsz; a < newsz; a += PGSIZE){
    mem = kalloc();
    if(mem == 0){
      // 分配物理内存失败，需要释放前面「因为for」已分配的页表项和物理内存
      uvmdealloc(pagetable, a, oldsz);
      return 0;
    }
    memset(mem, 0, PGSIZE);
    if(mappages(pagetable, a, PGSIZE, (uint64)mem, PTE_W|PTE_X|PTE_R|PTE_U) != 0){
      kfree(mem);// 映射失败，需要释放物理内存
      // 并释放前面已分配的页表项
      uvmdealloc(pagetable, a, oldsz);
      return 0;
    }
  }
  return newsz;
}

// Deallocate user pages to bring the process size from oldsz to
// newsz.  oldsz and newsz need not be page-aligned, nor does newsz
// need to be less than oldsz.  oldsz can be larger than the actual
// process size.  Returns the new process size.
uint64
uvmdealloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz)
{
  if(newsz >= oldsz)
    return oldsz;

  if(PGROUNDUP(newsz) < PGROUNDUP(oldsz)){
    // 计算需要释放的页表项数量
    int npages = (PGROUNDUP(oldsz) - PGROUNDUP(newsz)) / PGSIZE;
    // 解除从 PGROUNDUP(newsz) 开始的 npages 个页表项的映射
    uvmunmap(pagetable, PGROUNDUP(newsz), npages, 1);
  }

  return newsz;
}

// Recursively free page-table pages.
// All leaf mappings must already have been removed.
// 递归释放页表页，用于释放进程的页表，前提是所有叶子页已经被移除，如释放根页表必须先释放所有子页表
// 所谓叶子页就是存放进程数据的页，第3级页表指向其
void
freewalk(pagetable_t pagetable)
{
  // there are 2^9 = 512 PTEs in a page table.
  for(int i = 0; i < 512; i++){
    pte_t pte = pagetable[i];
    // 如果页表项有效且没有读写执行权限，说明不是叶子页表项
    if((pte & PTE_V) && (pte & (PTE_R|PTE_W|PTE_X)) == 0){
      // this PTE points to a lower-level page table.
      uint64 child = PTE2PA(pte);
      freewalk((pagetable_t)child);
      pagetable[i] = 0;
    } else if(pte & PTE_V){
      // 不能释放叶子页表项，因为叶子页表项指向的是进程数据
      panic("freewalk: leaf");
    }
  }
  kfree((void*)pagetable);
}

// Free user memory pages,
// then free page-table pages.
// 释放进程存数据的页面
void
uvmfree(pagetable_t pagetable, uint64 sz)
{
  if(sz > 0)
    //解除数据页的映射，然后释放数据页的页表空间
    uvmunmap(pagetable, 0, PGROUNDUP(sz)/PGSIZE, 1);
  // 递归释放页表页
  freewalk(pagetable);
}

// Given a parent process's page table, copy
// its memory into a child's page table.
// Copies both the page table and the
// physical memory.
// returns 0 on success, -1 on failure.
// frees any allocated pages on failure.
// 复制父进程的内存到子进程，包括页表和物理内存
int
uvmcopy(pagetable_t old, pagetable_t new, uint64 sz)
{
  pte_t *pte;
  uint64 pa, i;
  uint flags;
  char *mem;

  for(i = 0; i < sz; i += PGSIZE){
    if((pte = walk(old, i, 0)) == 0)
      panic("uvmcopy: pte should exist");
    if((*pte & PTE_V) == 0)
      panic("uvmcopy: page not present");
    pa = PTE2PA(*pte);
    flags = PTE_FLAGS(*pte);
    if((mem = kalloc()) == 0)
      goto err;
    // 复制数据
    memmove(mem, (char*)pa, PGSIZE);
    if(mappages(new, i, PGSIZE, (uint64)mem, flags) != 0){
      kfree(mem);
      goto err;
    }
  }
  return 0;
  // 错误，则释放已经复制的内存
 err:
  uvmunmap(new, 0, i / PGSIZE, 1);
  return -1;
}

// mark a PTE invalid for user access.
// used by exec for the user stack guard page.
void
uvmclear(pagetable_t pagetable, uint64 va)
{
  pte_t *pte;
  
  pte = walk(pagetable, va, 0);
  if(pte == 0)
    panic("uvmclear");
  *pte &= ~PTE_U; // 清除用户权限位，使页面不可访问
}

// Copy from kernel to user.
// Copy len bytes from src to virtual address dstva in a given page table.
// Return 0 on success, -1 on error.
int
copyout(pagetable_t pagetable, uint64 dstva, char *src, uint64 len)
{
  uint64 n, va0, pa0;

  while(len > 0){
    // 向下取整，得到当前页的起始地址
    va0 = PGROUNDDOWN(dstva);
    // 获取 va0 对应的物理地址
    pa0 = walkaddr(pagetable, va0);
    if(pa0 == 0)
      return -1;
    n = PGSIZE - (dstva - va0);
    if(n > len)
      n = len;
    // 如果n<len 说明当前页剩余空间不足，只能复制n字节
    memmove((void *)(pa0 + (dstva - va0)), src, n);

    // 继续处理下一页
    len -= n;
    src += n;
    dstva = va0 + PGSIZE;
  }
  return 0;
}

// Copy from user to kernel.
// Copy len bytes to dst from virtual address srcva in a given page table.
// Return 0 on success, -1 on error.
// 特点：用char* 表物理地址指针
// 将用户空间的数据复制到内核空间
int
copyin(pagetable_t pagetable, char *dst, uint64 srcva, uint64 len)
{
  /* uint64 n, va0, pa0;

  while(len > 0){
    va0 = PGROUNDDOWN(srcva);
    pa0 = walkaddr(pagetable, va0);
    if(pa0 == 0)
      return -1;
    n = PGSIZE - (srcva - va0);
    if(n > len)
      n = len;
    memmove(dst, (void *)(pa0 + (srcva - va0)), n);

    len -= n;
    dst += n;
    srcva = va0 + PGSIZE;
  }
  return 0; */
  return copyin_new(pagetable, dst, srcva, len);
}

// null-terminated string 即以'\0'结尾的字符串
// Copy a null-terminated string from user to kernel.
// Copy bytes to dst from virtual address srcva in a given page table,
// until a '\0', or max.
// Return 0 on success, -1 on error.
int
copyinstr(pagetable_t pagetable, char *dst, uint64 srcva, uint64 max)
{
  /* uint64 n, va0, pa0;
  int got_null = 0;

  while(got_null == 0 && max > 0){
    va0 = PGROUNDDOWN(srcva);
    pa0 = walkaddr(pagetable, va0);
    if(pa0 == 0)
      return -1;
    n = PGSIZE - (srcva - va0);
    if(n > max)
      n = max;

    char *p = (char *) (pa0 + (srcva - va0));
    while(n > 0){
      if(*p == '\0'){
        *dst = '\0';
        got_null = 1;
        break;
      } else {
        *dst = *p;
      }
      --n;
      --max;
      p++;
      dst++;
    }

    srcva = va0 + PGSIZE;
  }
  if(got_null){
    return 0;
  } else {
    return -1;
  } */
  return copyinstr_new(pagetable, dst, srcva, max);
}

//done! 2026-1-30 first time

// lab 3-1 print paget able when run pid=1
int axisz_pgtprint(pagetable_t pagetable, int depth) {
  // 递归打印
  for (int i = 0; i < 512; i++) {
    pte_t pte = pagetable[i];
    if (pte & PTE_V) {
      printf("..");
      for (int j = 0; j < depth; j++) {
        printf(" ..");
      }
      printf("%d: pte %p pa %p\n", i, pte, PTE2PA(pte)); // 输出pte内容和表项指向页框的物理地址
      if ((pte & (PTE_R | PTE_W | PTE_X))==0) {
        uint64 child = PTE2PA(pte);
        // 递归
        axisz_pgtprint((pagetable_t)child, depth + 1);
      }
    }
  }
  return 0;
}

int axisz_vmprint(pagetable_t pagetable){
  printf("page table %p\n",pagetable);
  return axisz_pgtprint(pagetable,0);
}


//====================lab3/task3====================
// 将页面src中(start,start+sz)的pte复制到dst页面中
// 以在lab3/task3中同一个进程的的用户页面和内核页面共持有一份存储在
// 物理内存中的数据
int axisz_kvmcopy_mapping(pagetable_t dst, pagetable_t src, uint64 start,
                          uint64 sz) {
  pte_t *pte;
  uint64 i, pa;
  // 为了避免重复映射故向上取整
  for (i = PGROUNDUP(start); i < start + sz; i += PGSIZE) {
    // 获取待映射页面的对应页表项
    if ((pte = walk(src, i, 0)) == 0) {
      panic("kvmcopy_mapping: pte should exist");
    }
    // 检验页表项是否存在，待映射的页面必须不能缺页
    if ((*pte & PTE_V) == 0) {
      panic("kvmcopy_mapping: page not present");
    }
    pa = PTE2PA(*pte);
    // 因为RISC-V中内核是无法访问用户页面的，故要将PTE_U位置0
    uint flags = PTE_FLAGS(*pte) & ~PTE_U;
    // TODO: 出现remap错误，需要弄清
    if (mappages(dst, i, PGSIZE, pa, flags) != 0) {
      goto err;
    }
  }

  return 0;
err:
  // 解除已经映射的页表项
  uvmunmap(dst, PGROUNDUP(start), (i - PGROUNDUP(start)) / PGSIZE, 0);
  return -1;
}


// 与uvmdealloc 类似用于将程序内存空间从oldsz变为newsz，但是不释放物理空间，实际的空间释放由uvmdealloc完成
uint64 axisz_kvmdealloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz) {
  if (newsz >= oldsz)
    return oldsz;
  if (PGROUNDUP(newsz) < PGROUNDUP(oldsz)) {
    uint64 npages = (PGROUNDUP(oldsz) - PGROUNDUP(newsz)) / PGSIZE;
    uvmunmap(pagetable, PGROUNDUP(newsz), npages, 0);
  }
  return newsz;
}