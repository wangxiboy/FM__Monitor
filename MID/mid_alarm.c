/*
 * mid_alarm.c —— 告警状态机实现
 * ============================================================================
 * 每个频点三个字节的状态：命中计数、状态、连续未命中计数（206×3 = 618B）。
 *
 * 调用约定（很重要，judge 必须遵守）：
 *   凡 state != IDLE 或 hit != 0 的频点，即使本轮分数为 0，也要调一次
 *   alarm_step(f, rssi, 0, 0, NULL)，否则它的计数永远不会衰减，
 *   一个偶发干扰会被永远记着。
 * ============================================================================
 */
#define LOG_TAG "ALARM"

#include <string.h>

#include "mid_alarm.h"
#include "mid_time.h"
#include "os_port.h"
#include "log.h"

static uint8_t  s_hit[FM_ALARM_CH];
static uint8_t  s_state[FM_ALARM_CH];
static uint8_t  s_miss[FM_ALARM_CH];
static uint16_t s_seq;
static uint8_t  s_threshold = FM_ALARM_THRESHOLD;
static uint8_t  s_hit_needed = FM_HIT_NEEDED;   /* 连中几轮升级 ALARM（HITS 可改）*/
static uint16_t s_active_cnt;

static inline int idx_of(uint16_t f10)
{
    if (f10 < FM_FREQ_MIN || f10 > FM_FREQ_MAX) {
        return -1;
    }
    return (int)((f10 - FM_FREQ_MIN) / 2u);   /* 0.2 MHz 通道 */
}

int alarm_init(void)
{
    memset(s_hit, 0, sizeof(s_hit));
    memset(s_state, 0, sizeof(s_state));
    memset(s_miss, 0, sizeof(s_miss));
    s_seq = 0u;
    s_active_cnt = 0u;
    s_threshold = FM_ALARM_THRESHOLD;
    s_hit_needed = FM_HIT_NEEDED;
    return APP_OK;
}

void alarm_set_hit_needed(uint8_t n)
{
    s_hit_needed = (uint8_t)((n < 1u) ? 1u : ((n > 9u) ? 9u : n));
}

uint8_t alarm_hit_needed(void)
{
    return s_hit_needed;
}

uint8_t alarm_hit_count(uint16_t f10)
{
    int i = idx_of(f10);
    return (i < 0) ? 0u : s_hit[i];
}

uint8_t alarm_state_at(uint16_t f10)
{
    int i = idx_of(f10);
    return (i < 0) ? (uint8_t)ALARM_ST_IDLE : s_state[i];
}

void alarm_set_threshold(uint8_t thr)
{
    s_threshold = (uint8_t)((thr < 1u) ? 1u : ((thr > 15u) ? 15u : thr));
}

uint16_t alarm_next_seq(void)
{
    s_seq++;
    if (s_seq == 0u) {
        s_seq = 1u;
    }
    return s_seq;
}

uint16_t alarm_active_count(void)
{
    return s_active_cnt;
}

void alarm_clear_all(void)
{
    (void)alarm_init();
}

static void fill_out(alarm_t *out, uint16_t f10, uint8_t rssi,
                     uint8_t score, uint8_t reason, uint8_t state)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->ts     = mid_time_now();
    out->freq   = f10;
    out->rssi   = rssi;
    out->score  = score;
    out->reason = reason;
    out->state  = state;
    out->seq    = alarm_next_seq();
}

int alarm_step(uint16_t f10, uint8_t rssi, uint8_t score, uint8_t reason,
               alarm_t *out)
{
    int i = idx_of(f10);
    int overflow = 0;

    if (i < 0) {
        return 0;
    }

    switch (s_state[i]) {
    case ALARM_ST_IDLE:
        if (score >= s_threshold) {
            s_hit[i]   = 1u;
            s_miss[i]  = 0u;
            s_state[i] = ALARM_ST_SUSPECT;
            /* HITS 1 时首轮就该升级为 ALARM（否则要等第 2 轮，
             * 与“HITS n = 连中 n 轮升级”的语义不一致）。 */
            if (s_hit[i] >= s_hit_needed) {
                s_state[i] = ALARM_ST_ALARM;
                s_active_cnt++;
                fill_out(out, f10, rssi, score, reason, ALARM_ST_ALARM);
                LOG_I("ALARM %u.%u MHz  level=%u score=%u reason=0x%02x hit=%u",
                      FM_FREQ_TO_MHZ(f10), FM_FREQ_FRAC(f10), rssi, score,
                      reason, s_hit[i]);
                return 1;
            }
            LOG_D("%u.%u suspect (score=%u, reason=0x%02x)", FM_FREQ_TO_MHZ(f10),
                  FM_FREQ_FRAC(f10), score, reason);
        }
        break;

    case ALARM_ST_SUSPECT:
        if (score >= s_threshold) {
            s_miss[i] = 0u;
            if (s_hit[i] < 255u) {
                s_hit[i]++;
            }
            if (s_hit[i] >= s_hit_needed) {
                s_state[i] = ALARM_ST_ALARM;
                s_active_cnt++;
                fill_out(out, f10, rssi, score, reason, ALARM_ST_ALARM);
                LOG_I("ALARM %u.%u MHz  level=%u score=%u reason=0x%02x hit=%u",
                      FM_FREQ_TO_MHZ(f10), FM_FREQ_FRAC(f10), rssi, score,
                      reason, s_hit[i]);
                return 1;
            }
        } else {
            s_hit[i] = 0u;
            s_state[i] = ALARM_ST_IDLE;
        }
        break;

    case ALARM_ST_ALARM:
        if (score >= s_threshold) {
            s_miss[i] = 0u;
            if (s_hit[i] < 255u) {
                s_hit[i]++;
            }
        } else {
            s_miss[i]++;
            if (s_miss[i] >= FM_HIT_CLEAR) {
                s_state[i] = ALARM_ST_CLOSED;
                s_hit[i] = 0u;          /* 归档后“再出现”重新按连中轮数确认 */
                if (s_active_cnt) {
                    s_active_cnt--;
                }
                fill_out(out, f10, rssi, score, reason, ALARM_ST_CLOSED);
                LOG_I("%u.%u MHz closed (signal gone)", FM_FREQ_TO_MHZ(f10),
                      FM_FREQ_FRAC(f10));
                return 1;               /* CLOSED 也要上报，让上位机收尾 */
            }
        }
        break;

    case ALARM_ST_CLOSED:
        if (score >= s_threshold) {
            if (s_hit[i] < 255u) {
                s_hit[i]++;
            }
            if (s_hit[i] >= s_hit_needed) {
                s_state[i] = ALARM_ST_ALARM;
                s_active_cnt++;
                fill_out(out, f10, rssi, score, reason, ALARM_ST_ALARM);
                LOG_I("%u.%u MHz ALARM again (reappeared)", FM_FREQ_TO_MHZ(f10),
                      FM_FREQ_FRAC(f10));
                return 1;
            }
        } else {
            s_hit[i] = 0u;
            s_state[i] = ALARM_ST_IDLE;
        }
        break;

    default:
        s_state[i] = ALARM_ST_IDLE;
        s_hit[i] = 0u;
        break;
    }

    (void)overflow;
    return 0;
}

void alarm_tick_round(void)
{
    /* 占位：当前设计不依赖它（衰减在 alarm_step 里做）。
     * 保留接口是为了将来改成"按轮衰减"时不动调用方。 */
}
