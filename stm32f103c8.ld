/*
 * stm32f103c8.ld —— STM32F103C8T6 链接脚本
 *
 * Flash 64 KB @ 0x08000000，RAM 20 KB @ 0x20000000。
 * 段布局：
 *   .isr_vector  中断向量表，放在 Flash 最开头（上电从这里取栈顶和复位入口）
 *   .text        代码与只读常量
 *   .ARM.exidx   异常索引（C++ 异常用，这里保留以兼容工具链）
 *   .data        有初值的全局变量：运行在 RAM，初值存在 Flash，启动时复制
 *   .bss         无初值的全局变量，启动时清零
 */

ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 64K
  RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 20K
}

/* 初始栈顶：RAM 末尾，栈从高地址往低地址长。 */
_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
  /* 向量表必须在 Flash 起始处，KEEP 防止被 --gc-sections 回收。 */
  .isr_vector :
  {
    KEEP(*(.isr_vector))
  } > FLASH

  .text :
  {
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH

  .ARM.exidx :
  {
    *(.ARM.exidx*)
  } > FLASH

  /* .data 的初值跟着 Flash 走，启动时由 Reset_Handler 复制到 RAM。 */
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT > FLASH
  _sidata = LOADADDR(.data);

  /* .bss 不占 Flash，启动时清零。 */
  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM

  /DISCARD/ : { *(.comment*) *(.note*) }

  /* 链接时检查：.bss 之后至少还要留 1 KB 给栈，否则直接报错。 */
  ASSERT(_ebss + 1024 <= _estack, "RAM overflow: reserve 1 KiB stack")
}
