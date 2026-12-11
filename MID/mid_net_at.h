/*
 * mid_net_at.h —— 上报节拍与命令分发
 * ============================================================================
 * 分工：
 *   bsp_esp8266.c  只管"AT 通不通"（状态机）
 *   mid_net_at.c   管"什么时候发什么"（节拍 + 缓存 + 补传）
 *   app_tasks.c    每 100ms 调一次 net_poll()
 *
 * 断网策略：告警进本地环形缓存（容量见 FM_NET_CACHE_LEN），
 * 一旦 ONLINE 就按序号补传，超出容量丢最旧的并计数 —— 丢的数据要能被看见，
 * 不能悄悄吞掉，否则报告里"零丢包"就是假的。
 * ============================================================================
 */
#ifndef MID_NET_AT_H
#define MID_NET_AT_H

#include <stdint.h>
#include "common.h"

/* 收到上位机命令时的回调（由 app 注册，命令会进 xCmdQ） */
typedef void (*net_cmd_cb_t)(const cmd_t *cmd);

int         net_init(void);
void        net_poll(void);

int         net_is_up(void);
const char *net_state_str(void);

/* 上报 */
int  net_send_alarm(const alarm_t *a);      /* 立即上报一条告警 */
int  net_send_spec(const spectrum_t *s);    /* 立即上报一次频谱 */
void net_request_spec(void);                /* 下一拍上报频谱 */
int  net_sync_time(void);                   /* 用 SNTP 对时 */

void net_set_cmd_cb(net_cmd_cb_t cb);

/* 发一行文本给上位机（TXT 帧）。不阻塞：进小队列，由 net_poll 统一发出。
 * 用于 STATUS / CAND 这类"节点回显一大段文字"的场景。 */
int  net_send_text(const char *line);

typedef struct {
    uint32_t sent_ok;
    uint32_t sent_fail;
    uint32_t cached;
    uint32_t dropped;
    uint32_t rx_cmd;
    uint32_t last_hb_ms;
    uint32_t last_spec_ms;
} net_stat_t;

void net_stat(net_stat_t *out);

#endif /* MID_NET_AT_H */
