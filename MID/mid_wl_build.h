/*
 * mid_wl_build.h —— 白名单"建库"引擎
 * ============================================================================
 * 为什么需要它：
 *   判定的前提是"知道什么叫正常"。如果一上电就拿着空表（或几条示例）去判，
 *   结果必然是满屏告警——这不是黑电台多，是白名单没建。
 *
 * 工作方式（建库模式下，每扫完一轮喂一次）：
 *   1) 统计：对每个频点累计"出现轮数 / 场强最小最大 / 白天是否出现 / 夜间是否出现"
 *   2) 找峰：只在明显高于噪声底、且比左右各 100kHz 都强的点上认定候选
 *      （这一步专治"强台的裙边被当成一个新台"，是误报的主要来源）
 *   3) 出清单：按命中率排序，交给人工确认
 *   4) 提交：把确认过的候选写进白名单并切到监测模式
 *
 * 设计取舍：
 *   - 只存 4 字节/频点（206 × 4 = 824B RAM），够用且不挤爆内存
 *   - 提交时"允许播出时段"默认填 0-0 = 全天允许。收窄时段是危险的：
 *     合法台若 24 小时播，你却把窗口设成 6-24，凌晨就会误报"夜间冒用"。
 *     只有在实测确认某台确实有停播时段时，才用 WL SETWIN 收窄。
 * ============================================================================
 */
#ifndef MID_WL_BUILD_H
#define MID_WL_BUILD_H

#include <stdint.h>
#include "common.h"

/* 一个候选台 */
typedef struct {
    uint16_t freq;          /* 0.1MHz                          */
    uint8_t  hits;          /* 多少轮里出现过                  */
    uint8_t  rounds;        /* 总共喂了多少轮                  */
    uint8_t  lv_min;
    uint8_t  lv_max;
    uint8_t  seen_day;
    uint8_t  seen_night;
} wl_cand_t;

/* 建库候选的命中率门限（%），默认 FM_WLB_MIN_HITS_PCT */
void     wlb_set_pct(uint8_t pct);
uint8_t  wlb_get_pct(void);

int      wlb_reset(void);

/* 喂一轮频谱。前提：spectrum_t 已算好 noise_floor 且 valid=1 */
int      wlb_feed(const spectrum_t *s);

uint16_t wlb_rounds(void);
uint16_t wlb_cand_count(void);
int      wlb_cand_get(uint16_t idx, wl_cand_t *out);

/* 按命中率门槛提交：hyp_pct = 至少"出现过 min_pct% 的轮次"才算合法台。
 * 返回写入白名单的条数；<0 表示失败。 */
int      wlb_commit(uint8_t min_pct, uint16_t *added);

/* 单个频点确认（人工看串口输出后逐条加） */
int      wlb_commit_one(uint16_t f10, uint16_t *added);

#endif /* MID_WL_BUILD_H */
