/*
 * mid_judge.c —— 判定引擎实现
 * ============================================================================
 * 三个实现上的取舍，答辩时会被问到：
 *
 * 1) 为什么噪声底用 30% 分位而不是平均值？
 *    平均值会被强台带偏；30% 分位落在"底噪平原"上，换天线、换地点只需重扫一次。
 *
 * 2) 为什么要做 25kHz 微调复扫？
 *    100kHz 步进下，"不在栅格上"这条永远不命中。复扫 9 个点找出能量峰的真实
 *    位置，才能判"这个台的频点规不规矩"。代价是每个可疑点约 220ms，
 *    所以每轮最多复扫 2 个点，避免拖长判定时间。
 *
 * 3) 为什么合法台"变弱"不告警？
 *    合法台夜间降功率/停播是正常行为。把它判成异常，结果就是每天凌晨报一片。
 *    代码里对应 w->rssi_min 那个分支：只记录，不加分。
 * ============================================================================
 */
#define LOG_TAG "JUDGE"

#include <string.h>

#include "mid_judge.h"
#include "mid_scan.h"
#include "mid_station_db.h"
#include "mid_alarm.h"
#include "mid_time.h"
#include "bsp_tea5767.h"
#include "os_port.h"
#include "log.h"

#define JUDGE_MAX_REFINE    2u      /* 每轮最多复扫几次（每次约 220ms） */

static uint8_t  s_threshold = FM_ALARM_THRESHOLD;
static judge_stat_t s_stat;

int mid_judge_init(void)
{
    s_threshold = FM_ALARM_THRESHOLD;
    memset(&s_stat, 0, sizeof(s_stat));
    return APP_OK;
}

void mid_judge_set_threshold(uint8_t thr)
{
    s_threshold = (uint8_t)CLAMP(thr, 1u, 15u);
    alarm_set_threshold(s_threshold);   /* 状态机用同一把尺子 */
}

uint8_t mid_judge_threshold(void)
{
    return s_threshold;
}

void mid_judge_stat(judge_stat_t *out)
{
    if (out) {
        *out = s_stat;
    }
}

/* --------------------------------------------------------- 频偏复扫 */
/* 在 f10 ±FM_FINE_SPAN_KHZ 之间以 25kHz 步进找能量峰，
 * 返回峰值相对 f10 的偏移（单位 kHz，带符号），失败返回 0。 */
static int16_t judge_refine_offset(uint16_t f10)
{
    int16_t best_off = 0;
    uint8_t best_lv = 0;
    int16_t off;

    /* 以 25kHz 步进在 ±100kHz 内扫 9 个点，找真正的峰。
     * （旧版按 0.1MHz 取整，9 个点其实是同一个频点，等于没扫。） */
    for (off = -(int16_t)FM_FINE_SPAN_KHZ; off <= (int16_t)FM_FINE_SPAN_KHZ;
         off += (int16_t)FM_FINE_STEP_KHZ) {
        int32_t  f_khz = (int32_t)f10 * 100 + off;
        uint8_t  lv;

        if (f_khz < (int32_t)FM_FREQ_MIN * 100 ||
            f_khz > (int32_t)FM_FREQ_MAX * 100) {
            continue;
        }
        if (tea5767_measure_khz((uint32_t)f_khz, &lv) != APP_OK) {
            continue;
        }
        if (lv > best_lv) {
            best_lv = lv;
            best_off = off;
        }
    }
    return best_off;
}

/* --------------------------------------------------------- 单点打分 */
uint8_t mid_judge_point(const spectrum_t *s, uint16_t f10, uint8_t rssi,
                        uint8_t *reason)
{
    uint8_t score = 0;
    uint8_t r = 0;
    const wl_entry_t *w;
    uint8_t floor_thr;

    if (s == NULL || reason == NULL) {
        return 0;
    }
    *reason = 0;
    floor_thr = (uint8_t)(s->noise_floor + FM_THR_MARGIN);
    w = wl_find(f10);

    if (w == NULL) {
        /* --- 不在白名单 ---
         * 邻频容差：±100 kHz 上有白名单台，说明这个点只是那个台的裙边
         * 或平顶的另一半（4 位场强 + 0.1MHz 步进下常见），不是新台。 */
        if (wl_find((uint16_t)(f10 - 1u)) == NULL &&
            wl_find((uint16_t)(f10 + 1u)) == NULL &&
            rssi > floor_thr) {
            /* +4 分 = 单独就能达到默认门限（FM_ALARM_THRESHOLD=4）：
             * “不在白名单 + 高于底噪 + 独立峰” 本身就是黑台的主证据，
             * 再加偏频/夜间/多轮命中就是加固。以前给 3 分、门限却是 6，
             * 导致一个新台在白天/夜间都到不了门限（要演示得先 THR 3）。 */
            score += 4u;
            r |= ALARM_R_NOT_IN_WL;
        }
        if (mid_time_is_night()) {
            score += 1u;
            r |= ALARM_R_NIGHT;
        }
    } else {
        /* --- 在白名单：看它有没有"越界" --- */
        if (rssi > (uint8_t)(w->rssi_max + FM_LEVEL_JUMP)) {
            score += 2u;
            r |= ALARM_R_LEVEL_JUMP;
        }
        /* 该停播的时段还在播：这是"冒用合法频点"最强的一条证据，单独可报警 */
        if (!mid_time_in_window(w->t_start, w->t_end) && rssi > floor_thr) {
            score += 4u;
            r |= ALARM_R_NIGHT;
        }
        /* 低于基线属于正常（夜间降功率），不加分也不告警 */
    }

    if (alarm_hit_count(f10) >= alarm_hit_needed()) {
        score += 2u;
        r |= ALARM_R_MULTI_HIT;
    }

    *reason = r;
    return score;
}

/* 本轮数据里的"独立峰"（与建库同一套找峰规则：平台取最右）。
 * 不在白名单的"新信号"只在这一步通过后才计分，否则合法台的裙边
 * 也会被当成新台（0.1MHz 步进下，一个台常占两个点）。 */
static int judge_is_peak(const spectrum_t *s, uint16_t f)
{
    uint16_t i = (uint16_t)(f - FM_FREQ_MIN);
    uint8_t  lv = s->rssi[i];

    if (i > 0u && lv < s->rssi[i - 1u]) {
        return 0;
    }
    if ((i + 1u) < FM_POINTS && lv <= s->rssi[i + 1u]) {
        return 0;
    }
    return 1;
}

/* --------------------------------------------------------- 一轮判定 */
uint8_t mid_judge_round(const spectrum_t *s, alarm_t *out, uint8_t max)
{
    uint16_t f;
    uint8_t  n = 0;
    uint8_t  refined = 0;
    uint32_t t0 = os_millis();

    memset(&s_stat, 0, sizeof(s_stat));

    if (s == NULL || out == NULL || max == 0u) {
        return 0u;
    }
    if (!s->valid) {
        LOG_W("spectrum invalid, skip judging");
        return 0u;
    }

    for (f = FM_FREQ_MIN; f <= FM_FREQ_MAX; f++) {
        uint8_t rssi = s->rssi[f - FM_FREQ_MIN];
        uint8_t reason = 0;
        uint8_t score;
        alarm_t one;

        s_stat.points_seen++;

        /* L0 粗筛：明显没信号的点，只做状态衰减就走 */
        if (rssi <= (uint8_t)(s->noise_floor + 2u)) {
            if (alarm_state_at(f) != ALARM_ST_IDLE || alarm_hit_count(f) != 0u) {
                (void)alarm_step(f, rssi, 0u, 0u, NULL);
            }
            continue;
        }

        score = mid_judge_point(s, f, rssi, &reason);

        /* 不在白名单的"新信号"只认本轮的独立峰；裙边/平顶另一半直接忽略
         * （邻频容差 + 找峰两道都不过的话，合法台会把自己报成黑台）。 */
        if ((reason & ALARM_R_NOT_IN_WL) != 0u && !judge_is_peak(s, f)) {
            score  = 0u;
            reason = 0u;
        }

        /* 全新的可疑点做一次频偏复扫；已经在跟踪的不再重复扫，省时间。
         * 复扫必须放在“够不够门限”的判断之前：否则一个不在白名单、
         * 只是略微偏频的新台，基础分 3 分永远够不到门限 6，
         * OFF_GRID 那 2 分永远加不上来，也就永远报不出来。
         * 只在“不在白名单且高于噪声底+4”(reason & ALARM_R_NOT_IN_WL) 时做，
         * 每轮最多 2 个点，每点约 220ms。 */
        if ((reason & ALARM_R_NOT_IN_WL) != 0u &&
            alarm_state_at(f) == ALARM_ST_IDLE && refined < JUDGE_MAX_REFINE) {
            int16_t off;
            refined++;
            s_stat.refined++;
            off = judge_refine_offset(f);
            if (off > (int16_t)FM_FINE_STEP_KHZ ||
                off < -(int16_t)FM_FINE_STEP_KHZ) {
                score += 2u;
                reason |= ALARM_R_OFF_GRID;
            }
            LOG_D("refine %u.%u ok, offset=%d kHz",
                  FM_FREQ_TO_MHZ(f), FM_FREQ_FRAC(f), (int)off);
        }

        /* 达不到门限：也要让状态机看到，否则计数不衰减 */
        if (score < s_threshold) {
            if (alarm_state_at(f) != ALARM_ST_IDLE || alarm_hit_count(f) != 0u) {
                (void)alarm_step(f, rssi, score, reason, NULL);
            }
            continue;
        }

        s_stat.candidates++;
        /* 诊断用 INFO 日志：每轮给每个过门限的频点打一行，
         * 现场能直接看到“判定在跑、分数多少、hit 到几了”。 */
        LOG_I("CAND %u.%u MHz  score=%u  rsn=0x%02x  hit=%u (before)",
              FM_FREQ_TO_MHZ(f), FM_FREQ_FRAC(f), score, reason,
              alarm_hit_count(f));

        if (alarm_step(f, rssi, score, reason, &one) != 0) {
            if (n < max) {
                out[n++] = one;
            } else {
                LOG_W("alarm queue full, drop %u.%u", FM_FREQ_TO_MHZ(f),
                      FM_FREQ_FRAC(f));
            }
        }
    }

    s_stat.cost_ms = os_millis() - t0;
    LOG_D("round: %u pts, %u cand, %u refine, %lu ms",
          s_stat.points_seen, s_stat.candidates, s_stat.refined,
          (unsigned long)s_stat.cost_ms);
    return n;
}
