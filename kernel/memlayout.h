// Physical memory layout

// qemu -machine virt is set up like this,
// based on qemu's hw/riscv/virt.c:
// 以下记录的都是各个区域的起始边界
// 00001000 -- boot ROM, provided by qemu，类似BIOS
// 02000000 -- CLINT 核心本地中断控制器，负责处理计时器等本地中断
// 0C000000 -- PLIC 可编程中断控制器，负责处理外部中断
// 10000000 -- uart0 串口0，用于与主机通信
// 10001000 -- virtio disk 虚拟磁盘，用于存储文件系统
// 80000000 -- boot ROM jumps here in machine mode 内核区域
//             -kernel loads the kernel here
// unused RAM after 80000000.

// the kernel uses physical memory thus:
// 80000000 -- entry.S, then kernel text and data
// end -- start of kernel page allocation area
// PHYSTOP -- end RAM used by the kernel

// qemu puts UART registers here in physical memory.
#define UART0 0x10000000L
// UART0_IRQ 10 串口0中断号
#define UART0_IRQ 10

// virtio mmio interface
#define VIRTIO0 0x10001000
// VIRTIO0_IRQ 1 虚拟磁盘中断号
#define VIRTIO0_IRQ 1

// local interrupt controller, which contains the timer.
#define CLINT 0x2000000L
// CLINT_MTIMECMP(hartid) 核心本地中断控制器的计时器比较寄存器，用于设置定时器中断
#define CLINT_MTIMECMP(hartid) (CLINT + 0x4000 + 8*(hartid))
// CLINT_MTIME 核心本地中断控制器的计时器值寄存器，用于获取当前时间
#define CLINT_MTIME (CLINT + 0xBFF8) // cycles since boot.

// qemu puts programmable interrupt controller here.
#define PLIC 0x0c000000L
// PLIC_PRIORITY 可编程中断控制器的优先级寄存器，用于设置中断优先级
#define PLIC_PRIORITY (PLIC + 0x0)
// PLIC_PENDING 可编程中断控制器的挂起寄存器，用于查看当前挂起的中断
#define PLIC_PENDING (PLIC + 0x1000)
// PLIC_MENABLE(hart) 可编程中断控制器的使能寄存器，用于使能核心本地中断
#define PLIC_MENABLE(hart) (PLIC + 0x2000 + (hart)*0x100)
// PLIC_SENABLE(hart) 可编程中断控制器的使能寄存器，用于使能外部中断
#define PLIC_SENABLE(hart) (PLIC + 0x2080 + (hart)*0x100)
// PLIC_MPRIORITY(hart) 可编程中断控制器的优先级寄存器，用于设置核心本地中断优先级
#define PLIC_MPRIORITY(hart) (PLIC + 0x200000 + (hart)*0x2000)
// PLIC_SPRIORITY(hart) 可编程中断控制器的优先级寄存器，用于设置外部中断优先级
#define PLIC_SPRIORITY(hart) (PLIC + 0x201000 + (hart)*0x2000)
// PLIC_MCLAIM(hart) 可编程中断控制器的中断 CLAIM 寄存器，用于获取核心本地中断号
#define PLIC_MCLAIM(hart) (PLIC + 0x200004 + (hart)*0x2000)
// PLIC_SCLAIM(hart) 可编程中断控制器的中断 CLAIM 寄存器，用于获取外部中断号    
#define PLIC_SCLAIM(hart) (PLIC + 0x201004 + (hart)*0x2000)

// the kernel expects there to be RAM
// for use by the kernel and user pages
// from physical address 0x80000000 to PHYSTOP.
#define KERNBASE 0x80000000L
// PAGESIZE 4096B = 4KB，可供内核与用户使用的页面数为 2^15页=128MB
#define PHYSTOP (KERNBASE + 128*1024*1024)

// map the trampoline page to the highest address,
// in both user and kernel space.
// TRAMPOLINE 0xFFFFF000 用于跳转至内核空间的 trampoline 页面
#define TRAMPOLINE (MAXVA - PGSIZE)

// map kernel stacks beneath the trampoline,
// each surrounded by invalid guard pages.
#define KSTACK(p) (TRAMPOLINE - ((p)+1)* 2*PGSIZE)

// User memory layout.
// Address zero first:
//   text
//   original data and bss
//   fixed-size stack
//   expandable heap
//   ...
//   TRAPFRAME (p->trapframe, used by the trampoline)
//   TRAMPOLINE (the same page as in the kernel)
#define TRAPFRAME (TRAMPOLINE - PGSIZE)
