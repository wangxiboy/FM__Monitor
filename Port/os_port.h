/*
 * os_port.h —— 操作系统抽象层
 * ============================================================================
 * 为什么要有这一层：
 *   上层（app/mid）只认这里的函数，一行 xTaskCreate / xQueueSend 都不许出现。
 *   将来把 FreeRTOS 换成 RT-Thread Nano、µC/OS，或者退化成裸机单任务，
 *   只改 Port/os_port_freertos.c 一个文件，app 与 mid 一行不动。
 *
 * 时延单位统一毫秒；超时常量：
 *   OS_WAIT_FOREVER  永久等待（任务上下文）
 *   OS_NO_WAIT       不等待
 * ============================================================================
 */
#ifndef OS_PORT_H
#define OS_PORT_H

#include <stdint.h>

#define OS_WAIT_FOREVER   0xFFFFFFFFu
#define OS_NO_WAIT        0u

typedef void *os_task_t;
typedef void *os_mutex_t;
typedef void *os_queue_t;
typedef void *os_event_t;

typedef void (*os_task_fn_t)(void *arg);

/* ---------------------------------------------------------- 内核 */
int      os_init(void);
int      os_task_create(os_task_t *task, const char *name, os_task_fn_t fn,
                        void *arg, uint32_t stack_words, int prio);
int      os_start(void);            /* 不返回（除非启动失败）        */
uint32_t os_millis(void);
uint32_t os_uptime_s(void);

/* 剩余可用堆（字节），用于运行期监控与故障定位 */
uint32_t os_heap_free(void);

/* 软复位（会先花 20ms 把日志刷出去） */
void     os_reboot(void);

/* 喂狗：由 MonTask 每秒调用，其它任务卡死时不喂就能复位 */
void     os_wdg_feed(void);
void     os_delay_ms(uint32_t ms);
int      os_is_running(void);
uint32_t os_task_stack_free(os_task_t task);   /* 剩余栈，单位：字       */
const char *os_task_name(os_task_t task);

/* ------------------------------------------------------ 互斥量 */
os_mutex_t os_mutex_create(void);
int        os_mutex_lock(os_mutex_t m, uint32_t timeout_ms);
int        os_mutex_unlock(os_mutex_t m);

/* -------------------------------------------------------- 队列 */
os_queue_t os_queue_create(uint32_t item_size, uint32_t depth);
int        os_queue_put(os_queue_t q, const void *item, uint32_t timeout_ms);
int        os_queue_get(os_queue_t q, void *item, uint32_t timeout_ms);
int        os_queue_peek(os_queue_t q, void *item);
uint32_t   os_queue_count(os_queue_t q);
int        os_queue_reset(os_queue_t q);

/* ---------------------------------------------------- 事件组 */
os_event_t os_event_create(void);
int        os_event_set(os_event_t e, uint32_t bits);
int        os_event_clear(os_event_t e, uint32_t bits);
/* 等待 bits 中任意/全部位置位；clear=1 时等到后自动清。返回当前位图。 */
uint32_t   os_event_wait(os_event_t e, uint32_t bits, int wait_all,
                         int clear, uint32_t timeout_ms);
uint32_t   os_event_get(os_event_t e);

/* -------------------------------------------------- 临界区 */
/* 只包极短的代码；不许在临界区里调用任何 os_ 阻塞函数 */
uint32_t os_enter_critical(void);
void     os_exit_critical(uint32_t state);

/* 供 Port 层回调实现使用（应用不应直接调用） */
void os_on_scheduler_start(void);

#endif /* OS_PORT_H */
