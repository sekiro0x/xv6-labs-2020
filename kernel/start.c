#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"

void main();
void timerinit();

// entry.S needs one stack per CPU.
__attribute__ ((aligned (16))) char stack0[4096 * NCPU];

// a scratch area per CPU for machine-mode timer interrupts.
uint64 timer_scratch[NCPU][5];

// assembly code in kernelvec.S for machine-mode timer interrupt.
extern void timervec();

// entry.S jumps here in machine mode on stack0.
void
start()
{
  // set M Previous Privilege mode to Supervisor, for mret.
  unsigned long x = r_mstatus();
  x &= ~MSTATUS_MPP_MASK;
  // 将机器之前的特权级设置为Supervisor模式『实际上现在是Machine模式』，
  // 从而使调用mret时返回Supervisor模式。
  x |= MSTATUS_MPP_S;
  w_mstatus(x);

  // set M Exception Program Counter to main, for mret.
  // requires gcc -mcmodel=medany
  // 将Supervisor模式下的异常处理程序设置为main函数，
  // 从而在调用mret时跳转到main函数。
  // 但是实际上机器模式下并没有发生中断，执行mret指令之后发现mstatus是S模式
  // 与当前模式不同，玩了一手偷梁换柱
  w_mepc((uint64)main);

  // disable paging for now.
  w_satp(0);

  // delegate all interrupts and exceptions to supervisor mode.
  // 将所有中断和异常都委托给Supervisor模式，
  // 从而在Supervisor模式下处理它们。
  // 异常委托
  w_medeleg(0xffff);
  // 中断委托
  w_mideleg(0xffff);
  w_sie(r_sie() | SIE_SEIE | SIE_STIE | SIE_SSIE);

  // ask for clock interrupts.
  timerinit();

  // keep each CPU's hartid in its tp register, for cpuid().
  int id = r_mhartid();
  w_tp(id);

  // switch to supervisor mode and jump to main().
  asm volatile("mret");
}

// set up to receive timer interrupts in machine mode,
// which arrive at timervec in kernelvec.S,
// which turns them into software interrupts for
// devintr() in trap.c.
void
timerinit()
{
  // each CPU has a separate source of timer interrupts.
  int id = r_mhartid();

  // ask the CLINT for a timer interrupt.
  // T时钟周期
  int interval = 1000000; // cycles; about 1/10th second in qemu.
  //*(uint64*)CLINT_MTIME 先将CLINT_MTIME内存地址转换为uint64指针，
  // 然后解引用该指针，获取当前时间值『即从机器启动到现在所经历过的时间周期数』
  // 设置寄存器MTIMECMP的值为下一次时间中断的时间周期数
  *(uint64*)CLINT_MTIMECMP(id) = *(uint64*)CLINT_MTIME + interval;

  // prepare information in scratch[] for timervec.
  // scratch[0..2] : space for timervec to save registers.
  // scratch[3] : address of CLINT MTIMECMP register.
  // scratch[4] : desired interval (in cycles) between timer interrupts.
  uint64 *scratch = &timer_scratch[id][0];
  scratch[3] = CLINT_MTIMECMP(id);
  scratch[4] = interval;
  w_mscratch((uint64)scratch);

  // set the machine-mode trap handler.
  // M模式唯一要处理的中断时时间中断，
  // 其他中断都由Supervisor模式处理。
  w_mtvec((uint64)timervec);

  // enable machine-mode interrupts.
  w_mstatus(r_mstatus() | MSTATUS_MIE);

  // enable machine-mode timer interrupts.
  // MIE_MEIE exception interrupt enable
  // MIE_MTIE timer interrupt enable
  // MIE_MSIE software interrupt enable
  w_mie(r_mie() | MIE_MTIE | MIE_MSIE);
}
