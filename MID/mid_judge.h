/*
 * mid_judge.h —— 黑电台判定引擎（本题的分数主要在这里）
 * ============================================================================
 * 判定不是"一个门限"，而是一条过滤链。每一级都能单独讲、单独调：
 *
 *   L0 粗筛   低于「噪声底 + 2」的点直接跳过（省掉 90% 计算）
 *   L1 白名单 不在表里且高于噪声底 + 4             +3
 *   L2 栅格   能量峰偏离 100kHz 栅格超过 25kHz      +2
 *   L3 时段   夜间出现 / 合法台在该停播的时段还在播  +1 / +2
 *   L4 突变   高于白名单上限 4 级以上                +2
 *   L5 频偏   IF 计数明显偏离                       +2
 *   L6 投票   连续 3 轮命中                         +2
 *   合计 ≥ 6 分触发告警，再交给 mid_alarm 的状态机做时间维度上的确认。
 * ============================================================================
 */
#ifndef MID_JUDGE_H
#define MID_JUDGE_H

#include <stdint.h>
#include "common.h"

int      mid_judge_init(void);

/* 判定一轮。out 最多装 max 条，返回实际条数（0 表示本轮没有新告警）。
 * 注意：本函数会阻塞（可疑点要做 25kHz 微调复扫），只许在 JudgeTask 里调。 */
uint8_t  mid_judge_round(const spectrum_t *s, alarm_t *out, uint8_t max);

/* 单点打分，暴露出来便于单元测试与报告里的表格 */
uint8_t  mid_judge_point(const spectrum_t *s, uint16_t f10, uint8_t rssi,
                         uint8_t *reason);

/* 统计：本轮判了多少点、复扫了几次、耗时多少 */
typedef struct {
    uint16_t points_seen;
    uint8_t  candidates;
    uint8_t  refined;
    uint32_t cost_ms;
} judge_stat_t;

void mid_judge_stat(judge_stat_t *out);
void mid_judge_set_threshold(uint8_t thr);
uint8_t mid_judge_threshold(void);

#endif /* MID_JUDGE_H */
