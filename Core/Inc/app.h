/*
 * app.h —— 应用层对外的接口（只给 main.c 和 app_console.c 用）
 * ============================================================================
 * 任务函数本身是 static，外部只能通过这几个函数跟应用交互。
 * ============================================================================
 */
#ifndef APP_H
#define APP_H

#include "common.h"

int  app_init(void);
int  app_self_test(void);

/* 请求立即扫描一轮（按键、串口命令、网络命令都走这里） */
void app_request_scan(void);

/* 命令投递（console 和 net 用它，避免各自去拿队列句柄） */
int  app_post_cmd(const cmd_t *c);

/* 取最近一轮频谱（只读指针，可能为 NULL）。网络任务用它发快照。 */
spectrum_t *app_peek_spectrum(void);

/* 当前工作模式：FM_MODE_BUILD（建库）/ FM_MODE_MONITOR（监测） */
uint8_t app_mode(void);

/* ---- 文本报告：串口与网络共用同一份格式 ----
 * 每产出一行就回调一次；串口侧传 log 输出，网络侧传 net_send_text。 */
typedef void (*app_emit_fn)(const char *line);

void app_report_status(app_emit_fn emit);
void app_report_candidates(app_emit_fn emit);
void app_report_whitelist(app_emit_fn emit);

/* 串口命令行轮询（由 UiTask 周期调用） */
void app_console_poll(void);

/* “听台”模式：把 TEA5767 停在 f10（0.1MHz 单位），暂停自动扫描；
 * 传 0 或调 app_request_scan() 退出。 */
int      app_listen_start(uint16_t f10);
void     app_listen_stop(void);
uint16_t app_listen_freq(void);

#endif /* APP_H */
