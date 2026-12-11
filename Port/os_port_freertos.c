/*
 * os_port_freertos.c —— os_port.h 的 FreeRTOS 实现
 * ============================================================================
 * 这是全工程唯一允许 include FreeRTOS 头文件的地方。
 * 其余所有 .c 只包含 os_port.h。
 * ============================================================================
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "event_groups.h"

#include "os_port.h"
#include "stm32f10x.h"
#include "hw_port.h"

static volatile int s_running = 0;

/* ------------------------------------------------------------------ 内核 */
int os_init(void)
{
    s_running = 0;
    return 0;
}

int os_task_create(os_task_t *task, const char *name, os_task_fn_t fn,
                   void *arg, uint32_t stack_words, int prio)
{
    BaseType_t r;
    TaskHandle_t h = NULL;

    if (stack_words < 96u) {
        stack_words = 96u;          /* 低于这个值一定栈溢出，直接兜底 */
    }

    r = xTaskCreate((TaskFunction_t)fn, name, (uint16_t)stack_words, arg,
                    (UBaseType_t)prio, &h);
    if (r != pdPASS) {
        return -1;
    }
    if (task) {
        *task = (os_task_t)h;
    }
    return 0;
}

int os_start(void)
{
    s_running = 1;
    os_on_scheduler_start();
    vTaskStartScheduler();
    s_running = 0;
    return -1;                      /* 只有内存不足才会走到这里 */
}

uint32_t os_millis(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
        return 0;
    }
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

uint32_t os_uptime_s(void)
{
    return os_millis() / 1000u;
}

void os_delay_ms(uint32_t ms)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        if (ms == 0u) {
            taskYIELD();
        } else {
            vTaskDelay(pdMS_TO_TICKS(ms));
        }
    } else {
        /* 调度器还没起来：用 DWT 忙等，避免死锁 */
        extern void hw_delay_ms(uint32_t);
        hw_delay_ms(ms);
    }
}

int os_is_running(void)
{
    return s_running && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
}

uint32_t os_task_stack_free(os_task_t task)
{
    if (task == NULL) {
        return 0;
    }
    return (uint32_t)uxTaskGetStackHighWaterMark((TaskHandle_t)task);
}

const char *os_task_name(os_task_t task)
{
    if (task == NULL) {
        return "-";
    }
    return pcTaskGetName((TaskHandle_t)task);
}

/* ---------------------------------------------------------------- 互斥量 */
os_mutex_t os_mutex_create(void)
{
    return (os_mutex_t)xSemaphoreCreateMutex();
}

int os_mutex_lock(os_mutex_t m, uint32_t timeout_ms)
{
    if (m == NULL) {
        return -1;
    }
    TickType_t to = (timeout_ms == OS_WAIT_FOREVER) ? portMAX_DELAY
                                                    : pdMS_TO_TICKS(timeout_ms);
    return (xSemaphoreTake((SemaphoreHandle_t)m, to) == pdTRUE) ? 0 : -1;
}

int os_mutex_unlock(os_mutex_t m)
{
    if (m == NULL) {
        return -1;
    }
    return (xSemaphoreGive((SemaphoreHandle_t)m) == pdTRUE) ? 0 : -1;
}

/* ------------------------------------------------------------------ 队列 */
os_queue_t os_queue_create(uint32_t item_size, uint32_t depth)
{
    if (item_size == 0u || depth == 0u) {
        return NULL;
    }
    return (os_queue_t)xQueueCreate((UBaseType_t)depth, (UBaseType_t)item_size);
}

int os_queue_put(os_queue_t q, const void *item, uint32_t timeout_ms)
{
    TickType_t to = (timeout_ms == OS_WAIT_FOREVER) ? portMAX_DELAY
                                                    : pdMS_TO_TICKS(timeout_ms);
    if (q == NULL || item == NULL) {
        return -1;
    }
    return (xQueueSend((QueueHandle_t)q, item, to) == pdTRUE) ? 0 : -1;
}

int os_queue_get(os_queue_t q, void *item, uint32_t timeout_ms)
{
    TickType_t to = (timeout_ms == OS_WAIT_FOREVER) ? portMAX_DELAY
                                                    : pdMS_TO_TICKS(timeout_ms);
    if (q == NULL || item == NULL) {
        return -1;
    }
    return (xQueueReceive((QueueHandle_t)q, item, to) == pdTRUE) ? 0 : -1;
}

int os_queue_peek(os_queue_t q, void *item)
{
    if (q == NULL || item == NULL) {
        return -1;
    }
    return (xQueuePeek((QueueHandle_t)q, item, 0) == pdTRUE) ? 0 : -1;
}

uint32_t os_queue_count(os_queue_t q)
{
    if (q == NULL) {
        return 0;
    }
    return (uint32_t)uxQueueMessagesWaiting((QueueHandle_t)q);
}

int os_queue_reset(os_queue_t q)
{
    if (q == NULL) {
        return -1;
    }
    xQueueReset((QueueHandle_t)q);
    return 0;
}

/* ---------------------------------------------------------------- 事件组 */
os_event_t os_event_create(void)
{
    return (os_event_t)xEventGroupCreate();
}

int os_event_set(os_event_t e, uint32_t bits)
{
    if (e == NULL) {
        return -1;
    }
    return (xEventGroupSetBits((EventGroupHandle_t)e, (EventBits_t)bits) != 0u) ? 0 : -1;
}

int os_event_clear(os_event_t e, uint32_t bits)
{
    if (e == NULL) {
        return -1;
    }
    xEventGroupClearBits((EventGroupHandle_t)e, (EventBits_t)bits);
    return 0;
}

uint32_t os_event_wait(os_event_t e, uint32_t bits, int wait_all,
                       int clear, uint32_t timeout_ms)
{
    EventBits_t r;
    TickType_t to = (timeout_ms == OS_WAIT_FOREVER) ? portMAX_DELAY
                                                    : pdMS_TO_TICKS(timeout_ms);
    if (e == NULL) {
        return 0;
    }
    r = xEventGroupWaitBits((EventGroupHandle_t)e, (EventBits_t)bits,
                            clear ? pdTRUE : pdFALSE,
                            wait_all ? pdTRUE : pdFALSE,
                            to);
    return (uint32_t)r;
}

uint32_t os_event_get(os_event_t e)
{
    if (e == NULL) {
        return 0;
    }
    return (uint32_t)xEventGroupGetBits((EventGroupHandle_t)e);
}

/* ---------------------------------------------------------------- 临界区 */
uint32_t os_enter_critical(void)
{
    uint32_t pm;
    __asm volatile ("mrs %0, primask" : "=r" (pm) :: "memory");
    __asm volatile ("cpsid i" ::: "memory");
    return pm;
}

void os_exit_critical(uint32_t state)
{
    if ((state & 1u) == 0u) {
        __asm volatile ("cpsie i" ::: "memory");
    }
}

uint32_t os_heap_free(void)
{
    return (uint32_t)xPortGetFreeHeapSize();
}

void os_reboot(void)
{
    os_delay_ms(20);
    NVIC_SystemReset();
}

void os_wdg_feed(void)
{
    hw_wdg_feed();
}

/* 调度器启动回调：可在此处打开 LED 之类，默认空实现 */
__attribute__((weak)) void os_on_scheduler_start(void)
{
}
