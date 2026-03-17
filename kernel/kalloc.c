// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

//===============lab6================
//实现引用计数
struct spinlock reflock;
// 用于访问物理页引用计数数组
#define PA2PGREF_ID(p) (((p)-KERNBASE)/PGSIZE)
#define PGREF_MAX_ENTRIES PA2PGREF_ID(PHYSTOP)

int pageref[PGREF_MAX_ENTRIES]; // 从 KERNBASE 开始到 PHYSTOP 之间的每个物理页的引用计数
// note:  reference counts are incremented on fork, not on mapping. this means that
//        multiple mappings of the same physical page within a single process are only
//        counted as one reference.
//        this shouldn't be a problem, though. as there's no way for a user program to map
//        a physical page twice within it's address space in xv6.

// 通过物理地址获得引用计数
#define PA2PGREF(p) pageref[PA2PGREF_ID((uint64)(p))]

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

void
kinit()
{
  initlock(&reflock, "reflock"); //初始化引用数组的锁
  initlock(&kmem.lock, "kmem");
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by v,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  //这一步只有引用计数变成0时才会被调用
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");
  

  acquire(&reflock);
  // only refcount==0 can delete
  // 因为没map时因为异常而释放会导致引用数为0
  if (--pageref[PA2PGREF_ID((uint64)pa)] <= 0) {
    // Fill with junk to catch dangling refs.
    memset(pa, 1, PGSIZE);

    r = (struct run *)pa;

    acquire(&kmem.lock);
    r->next = kmem.freelist;
    kmem.freelist = r;
    release(&kmem.lock);
  }
  release(&reflock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
    kmem.freelist = r->next;
  release(&kmem.lock);

  if(r){
    memset((char*)r, 5, PGSIZE); // fill with junk
    // 分配物理页面成功后要将其refcount置1
    pageref[PA2PGREF_ID((uint64)r)]=1;//因为刚分配的页面还没有映射故不用加锁
  }

  return (void*)r;
}


//==============lab6===============
//引用计数处理逻辑
void tarnished_incrementref(uint64 pa){
  int ref_id = PA2PGREF_ID((uint64)pa);
  acquire(&reflock);
  pageref[ref_id]++;
  release(&reflock);
}


//为vm中COW所调用，真正实现COW新的共享页面分配
//此处只负责分配页面，对应的页表项标志位由vm中COW function 设置
void* tarnished_cow_derefcount(uint64 pa){
  acquire(&reflock);
  int refcount = PA2PGREF(pa);
  //由于COW是在访问COW位有效的页面才触发，故refcount==1表示当前页面已经
  //只有一个进程引用了，故可以直接分配给需要的进程
  //这样可以确保系统中不存在：两个进程都cow分配新页面导致原理的页面游荡，从而导致内存泄漏
  if(refcount<=1){
    release(&reflock);
    return (void*)pa;
  }
  //分配页面，
  uint64 new = (uint64)kalloc();
  if(new==0){
    release(&reflock);
    return 0;
  }
  pageref[PA2PGREF_ID(pa)]--;//refcount -1
  //将复制数据
  memmove((void*)new,(void*)pa,PGSIZE);
  release(&reflock);
  return (void*)new;
} 