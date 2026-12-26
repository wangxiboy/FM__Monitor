/*
 * mid_alarm.h —— 告警状态机
 * ============================================================================
 * 告警不是"一次判定"，而是一个有状态的过程：
 *
 * 状态按 0.2 MHz 通道跟踪（93.3/93.4 同一通道）：平顶两 bin 轮间抖动不会把命中拆散。
 *    IDLE ──分数≥阈值──► SUSPECT ──连续命中──► ALARM ──信号消失N轮──► CLOSED
 *      ▲                    │                                        │
 *      └────未再命中────────┘                                        │
 *      └────────────────── 再次出现 ◄───────────────────────────────┘
 *
 * 这样做的意义：单轮噪声不会直接报警（误报的主要来源），
 * 真正的黑电台会一直在，连续几轮必然命中。
 * ============================================================================
 */
#ifndef MID_ALARM_H
#define MID_ALARM_H

#include <stdint.h>
#include "common.h"

int      alarm_init(void);

/* 推进一个频点的状态机；需要有告警输出时填 out 并返回 1 */
int      alarm_step(uint16_t f10, uint8_t rssi, uint8_t score, uint8_t reason,
                    alarm_t *out);

/* 连续命中计数（judge 里 +分用） */
uint8_t  alarm_hit_count(uint16_t f10);

/* 判定门限要和 mid_judge 保持一致（THR 命令改的是判定阈值） */
void     alarm_set_threshold(uint8_t thr);
uint8_t  alarm_state_at(uint16_t f10);

/* 连中几轮才升级 ALARM（默认 FM_HIT_NEEDED=3；HITS 命令可改，演示可设 1） */
void     alarm_set_hit_needed(uint8_t n);
uint8_t  alarm_hit_needed(void);

uint16_t alarm_next_seq(void);
uint16_t alarm_active_count(void);
void     alarm_clear_all(void);

/* 每轮扫描后调用一次：本轮没被点到的频点命中计数衰减 */
void     alarm_tick_round(void);

#endif /* MID_ALARM_H */
