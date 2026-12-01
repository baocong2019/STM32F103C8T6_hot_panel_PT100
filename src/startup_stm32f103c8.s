/*
 * startup_stm32f103c8.s —— 启动文件（GNU as 语法）
 *
 * 上电后 CPU 先从 0x08000000 取两个 32 位数：
 *   第 1 个是初始栈顶（_estack，链接脚本里定义为 RAM 末尾），
 *   第 2 个是复位入口（Reset_Handler）。
 * 后面的表就是中断向量表；本工程只实现 SysTick，其余都指向 Default_Handler。
 *
 * Reset_Handler 做三件事：
 *   1. 把 .data 的初值从 Flash 复制到 RAM；
 *   2. 把 .bss 清零；
 *   3. 调用 SystemInit()（配 72 MHz 时钟）和 main()。
 */

.syntax unified
.cpu cortex-m3
.thumb

/* 中断向量表放在 Flash 最开头，链接脚本里用 KEEP 保证不会被回收。 */
.section .isr_vector,"a",%progbits
.global g_pfnVectors
g_pfnVectors:
  .word _estack          /* 0: 初始栈顶 */
  .word Reset_Handler    /* 1: 复位 */
  .word Default_Handler  /* 2: NMI */
  .word Default_Handler  /* 3: HardFault */
  .word Default_Handler  /* 4: MemManage */
  .word Default_Handler  /* 5: BusFault */
  .word Default_Handler  /* 6: UsageFault */
  .word 0                /* 7–10: 保留 */
  .word 0
  .word 0
  .word 0
  .word Default_Handler  /* 11: SVCall */
  .word Default_Handler  /* 12: DebugMon */
  .word 0                /* 13: 保留 */
  .word Default_Handler  /* 14: PendSV */
  .word SysTick_Handler  /* 15: SysTick，1 ms 节拍 */
  .rept 60               /* 16–75: 外部中断；本工程不使用，全部走默认处理 */
  .word Default_Handler
  .endr

/* 复位处理：复制 .data、清零 .bss、初始化时钟、进 main。 */
.section .text.Reset_Handler,"ax",%progbits
.global Reset_Handler
.type Reset_Handler,%function
.thumb_func
Reset_Handler:
  ldr r0, =_sidata      /* .data 在 Flash 中的起始地址 */
  ldr r1, =_sdata       /* .data 在 RAM 中的起始地址 */
  ldr r2, =_edata
1:
  cmp r1, r2
  bcs 2f
  ldr r3, [r0], #4
  str r3, [r1], #4
  b 1b
2:
  ldr r1, =_sbss
  ldr r2, =_ebss
  movs r3, #0
3:
  cmp r1, r2
  bcs 4f
  str r3, [r1], #4
  b 3b
4:
  bl SystemInit         /* system_stm32f10x.c：切到 72 MHz */
  bl main               /* 进入主循环，正常不会返回 */
  b Default_Handler

/* 未实现的异常/中断都停在这里，方便调试时定位。 */
.section .text.Default_Handler,"ax",%progbits
.global Default_Handler
.type Default_Handler,%function
.thumb_func
Default_Handler:
  b Default_Handler
