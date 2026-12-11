/*
 * main.c —— 上电入口
 * ============================================================================
 * 只做四件事，看完就懂：
 *   1) 硬件初始化（时钟、GPIO、外设）        hw_init()
 *   2) 打印版本与自检结果                    log_init() + 自检
 *   3) 创建同步对象与任务                    app_init()
 *   4) 启动调度器（不返回）                  os_start()
 *
 * 任何业务逻辑都不许写在这里。想加功能，去 app_tasks.c 加任务，或者去 mid/ 加模块。
 * ============================================================================
 */
#define LOG_TAG "MAIN"

#include "app_config.h"
#include "common.h"
#include "hw_port.h"
#include "os_port.h"
#include "log.h"

extern int app_init(void);      /* app_tasks.c */
extern int app_self_test(void);

static void boot_banner(void)
{
    LOG_I("==============================================");
    LOG_I(" FM black-station monitor  v%s  hw=%s", FM_FW_VERSION, FM_HW_VERSION);
    LOG_I(" build: " __DATE__ " " __TIME__);
    {
        uint32_t clk = 0;
        hw_clock_info(&clk);
        LOG_I(" sysclk = %lu Hz", (unsigned long)clk);
    }
    LOG_I("----------------------------------------------");
}

int main(void)
{
    /* SystemInit 已在启动文件里跑过，这里再初始化各外设与 DWT */
    (void)hw_init();

    log_init();
    boot_banner();

    (void)app_self_test();

    if (app_init() != 0) {
        LOG_E("app_init failed, reboot in 3s");
        hw_delay_ms(3000);
        os_reboot();
    }

    LOG_I("starting scheduler ...");
    (void)os_start();

    /* 只有内核内存不足才会走到这里 */
    LOG_E("scheduler not started (heap too small?)");
    for (;;) {
        hw_led_alarm(1);
        hw_delay_ms(200);
        hw_led_alarm(0);
        hw_delay_ms(200);
    }
}
