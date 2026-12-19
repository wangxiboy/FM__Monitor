/*
 * stm32f10x_it.c —— 异常入口（只放"出事了"的处理）
 * ============================================================================
 * 注意：SysTick_Handler / SVC_Handler / PendSV_Handler 由 FreeRTOS 端口提供
 *       （见 FreeRTOSConfig.h 里的宏映射），这里千万不要再定义一份，
 *       否则链接时会出现重复符号。
 *
 * 外设中断放在各自驱动文件里（hw_port_stm32f1.c / bsp_*.c），就近维护。
 * ============================================================================
 */
#include "stm32f10x.h"
#include "log.h"
#include "hw_port.h"

#define LOG_TAG "FAULT"

__attribute__((used)) static const char s_name_hard[]  = "HardFault(M3)";
__attribute__((used)) static const char s_name_mm[]    = "MemManage";
__attribute__((used)) static const char s_name_bus[]   = "BusFault";
__attribute__((used)) static const char s_name_usage[] = "UsageFault";

/* 故障现场转储：入参是异常栈帧指针（R0..PSR 连续 8 个字） */
__attribute__((noreturn, used))
void fault_dump_entry(uint32_t *sp, const char *what)
{
    LOG_E("!!! %s", what);
    LOG_E("R0=%08lx R1=%08lx R2=%08lx R3=%08lx",
          (unsigned long)sp[0], (unsigned long)sp[1],
          (unsigned long)sp[2], (unsigned long)sp[3]);
    LOG_E("R12=%08lx LR=%08lx PC=%08lx PSR=%08lx",
          (unsigned long)sp[4], (unsigned long)sp[5],
          (unsigned long)sp[6], (unsigned long)sp[7]);
    LOG_E("CFSR=%08lx HFSR=%08lx BFAR=%08lx",
          (unsigned long)SCB->CFSR, (unsigned long)SCB->HFSR,
          (unsigned long)SCB->BFAR);

    hw_led_alarm(1);
    for (;;) {
        hw_wdg_feed();      /* 别让看门狗把现场清掉，方便接调试器看 */
    }
}

#define FAULT_HANDLER(name, strsym)                                  \
    __attribute__((naked)) void name(void)                            \
    {                                                                 \
        __asm volatile (                                              \
            "   movs r0, #4        \n"                                \
            "   mov  r1, lr        \n"                                \
            "   tst  r0, r1        \n"                                \
            "   beq  1f            \n"                                \
            "   mrs  r0, psp       \n"   /* 故障发生在任务里（用 PSP）*/ \
            "   b    2f            \n"                                \
            "1: mrs  r0, msp       \n"   /* 故障发生在中断里（用 MSP）*/ \
            "2: ldr  r1, =" #strsym "  \n"                            \
            "   b    fault_dump_entry \n"                             \
            ::: "memory");                                            \
    }

FAULT_HANDLER(HardFault_Handler,  s_name_hard)
FAULT_HANDLER(MemManage_Handler,  s_name_mm)
FAULT_HANDLER(BusFault_Handler,   s_name_bus)
FAULT_HANDLER(UsageFault_Handler, s_name_usage)

void NMI_Handler(void)
{
    for (;;) { }
}

void DebugMon_Handler(void)
{
}

/* --------- FreeRTOS 钩子：都是"必须立刻看见"的错误 --------- */
void vApplicationStackOverflowHook(void *task, char *task_name)
{
    (void)task;
    (void)task_name;
    LOG_E("stack overflow in task %s", task_name ? task_name : "?");
    hw_led_alarm(1);
    for (;;) {
        hw_wdg_feed();
    }
}

void vApplicationMallocFailedHook(void)
{
    LOG_E("malloc failed, increase configTOTAL_HEAP_SIZE");
    hw_led_alarm(1);
    for (;;) {
        hw_wdg_feed();
    }
}
