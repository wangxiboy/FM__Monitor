/*
 * mid_log_ring.h —— 本地告警环形日志（内部 Flash，掉电不丢）
 * ============================================================================
 * 为什么要有它：网络会断、电脑会关，但"昨天晚上 98.7 出现过"这条证据必须留下来。
 *
 * 存储结构（6 页 × 1KB）：
 *   每页  [0..7] 页头 {magic 'LG01', seq}
 *         [16..] 记录区，每条 alarm_t = 16B，可放 63 条
 *   共 6×63 = 378 条，写满后回到第 1 页覆盖最旧的。
 *
 * 为什么不把 count 写进页头：Flash 不能原地改写，一改就得擦整页。
 * 所以"当前写到第几条"靠上电时扫描空白槽位恢复，只在翻页时擦一次。
 * 算过寿命：5 分钟一轮、每轮最多 1~2 条告警，一天约 30 页擦写，
 * 10 万次擦写寿命够跑 8 年以上。
 * ============================================================================
 */
#ifndef MID_LOG_RING_H
#define MID_LOG_RING_H

#include <stdint.h>
#include "common.h"

int      log_ring_init(void);

/* 追加一条；返回 APP_OK / APP_ERR_NOMEM（页都写满了且擦除失败） */
int      log_ring_append(const alarm_t *a);

uint16_t log_ring_count(void);
uint16_t log_ring_capacity(void);

/* idx: 0 = 最旧的一条；越界返回 APP_ERR_PARAM */
int      log_ring_get(uint16_t idx, alarm_t *out);

/* 清空（把 6 页全擦掉，约 0.2s） */
int      log_ring_clear(void);

typedef struct {
    uint8_t  pages_used;
    uint8_t  cur_page;
    uint8_t  cur_index;
    uint16_t total;
    uint32_t erases;
} log_ring_stat_t;

void     log_ring_stat(log_ring_stat_t *out);

#endif /* MID_LOG_RING_H */
