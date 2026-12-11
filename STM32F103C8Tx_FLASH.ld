/*
 * STM32F103C8T6 链接脚本
 *   64 KB Flash / 20 KB SRAM
 *   最后 8 KB（0x0800E000-0x0800FFFF）留给数据区：白名单 A/B 页 + 环形日志，
 *   在链接阶段就保留出来，程序写超了会直接报错，而不是运行到一半把数据区踩了。
 */
ENTRY(Reset_Handler)

_estack = 0x20005000;        /* SRAM 末尾，栈顶 */
_Min_Heap_Size  = 0x200;     /* newlib 用一点点堆（printf 内部），不是 FreeRTOS 堆 */
_Min_Stack_Size = 0x800;     /* 主栈，调度器启动前与中断使用 */

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 56K
  DATA  (r)   : ORIGIN = 0x0800E000, LENGTH = 8K
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 20K
}

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)

    KEEP(*(.init))
    KEEP(*(.fini))

    . = ALIGN(4);
    _etext = .;
  } >FLASH

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH

  .ARM : {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH

  .preinit_array :
  {
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
  } >FLASH

  .init_array :
  {
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
  } >FLASH

  .fini_array :
  {
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
  } >FLASH

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } >RAM AT> FLASH

  . = ALIGN(4);
  .bss :
  {
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM

  /* ---- 数据区占位：确保编译器不会把代码或常量放进这 8 KB ---- */
  .dataflash (NOLOAD) :
  {
    . = ALIGN(4);
    KEEP(*(.dataflash))
    . = ALIGN(4);
    . = . + (ORIGIN(DATA) + LENGTH(DATA) - .);
  } >DATA

  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM

  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
