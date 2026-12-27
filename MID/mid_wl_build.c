/*
 * mid_wl_build.c —— 建库引擎实现
 * ============================================================================
 * 只依赖 common.h / mid_time.h / mid_station_db.h，不碰任何硬件，
 * 因此在 PC 上可以喂 CSV 频谱文件跑同样的逻辑（调门槛时很有用）。
 * ============================================================================
 */
#define LOG_TAG "WLB"

#include <string.h>

#include "mid_wl_build.h"
#include "mid_station_db.h"
#include "mid_time.h"
#include "log.h"

/* 每个频点 4 字节 */
typedef struct {
    uint8_t hits;       /* 出现轮数（饱和 255）            */
    uint8_t lv_min;
    uint8_t lv_max;
    uint8_t flags;      /* bit0 白天出现, bit1 夜间出现    */
} wlb_slot_t;

#define WLB_DAY     BIT(0)
#define WLB_NIGHT   BIT(1)

#define WLB_MIN_HITS_PCT    60u     /* 至少 60% 的轮次出现过 */

static wlb_slot_t s_slot[FM_POINTS];
static uint16_t   s_rounds;
static uint8_t    s_pct = WLB_MIN_HITS_PCT;

/* 判定候选的门槛（与判定引擎同一套底噪逻辑，避免口径不一致） */
#define WLB_ABS_MIN_HITS    2u
#define WLB_PEAK_MARGIN     1u      /* 比左右邻居至少高 1 级才算独立峰 */

void wlb_set_pct(uint8_t pct)
{
    s_pct = (uint8_t)CLAMP(pct, 10u, 100u);
    LOG_I("build min_hits -> %u%%", s_pct);
}

uint8_t wlb_get_pct(void)
{
    return s_pct;
}

int wlb_reset(void)
{
    memset(s_slot, 0, sizeof(s_slot));
    s_rounds = 0u;
    LOG_I("build session reset");
    return APP_OK;
}

uint16_t wlb_rounds(void)
{
    return s_rounds;
}

int wlb_feed(const spectrum_t *s)
{
    uint16_t i;
    uint8_t  floor_thr;
    uint8_t  night;

    if (s == NULL || !s->valid) {
        return APP_ERR_PARAM;
    }
    if (s_rounds < 0xFFFFu) {
        s_rounds++;
    }
    night = mid_time_is_night() ? 1u : 0u;
    floor_thr = (uint8_t)(s->noise_floor + FM_THR_MARGIN);

    for (i = 0; i < FM_POINTS; i++) {
        uint8_t lv = s->rssi[i];

        /* 低于"底噪 + 余量"的点不统计：那是噪声，不是台 */
        if (lv <= floor_thr) {
            continue;
        }
        if (s_slot[i].hits < 255u) {
            s_slot[i].hits++;
        }
        if (s_slot[i].hits == 1u) {
            s_slot[i].lv_min = lv;
            s_slot[i].lv_max = lv;
        } else {
            if (lv < s_slot[i].lv_min) {
                s_slot[i].lv_min = lv;
            }
            if (lv > s_slot[i].lv_max) {
                s_slot[i].lv_max = lv;
            }
        }
        s_slot[i].flags |= night ? WLB_NIGHT : WLB_DAY;
    }
    return APP_OK;
}

/* 是不是一个"独立峰"：比左右各 100kHz 都强。
 * 强台的裙边会糊到邻频，这样一滤，一个台就不会被记成三个峰。
 *
 * 注意：TEA5767 的场强只有 4 位（0~15 级），0.1MHz 一个点的情况下
 * 一个真实电台常常是"两个相邻点一样高"的平顶（比如 15,15）。
 * 原来的判据是"必须比左右都高 2 级以上"（lv <= 邻居+1 就否），
 * 平顶会被两侧互相否掉，结果 9 轮 0 候选。改成"平台取最右一个点"：
 *   - 左边有更高的（lv < 左）→ 不是峰（左坡）
 *   - 右边相等或更高（lv <= 右）→ 让给右边那个点
 * 这样平顶只留一个、单点峰照样保留。 */
static int is_peak(uint16_t i)
{
    uint8_t lv = s_slot[i].lv_max;

    if (i > 0u && s_slot[i - 1u].hits != 0u &&
        lv < s_slot[i - 1u].lv_max) {
        return 0;
    }
    if ((i + 1u) < FM_POINTS && s_slot[i + 1u].hits != 0u &&
        lv <= s_slot[i + 1u].lv_max) {
        return 0;
    }
    return 1;
}

static uint8_t hit_threshold(uint8_t min_pct)
{
    uint32_t th;

    if (min_pct == 0u) {
        min_pct = WLB_MIN_HITS_PCT;
    }
    th = ((uint32_t)s_rounds * min_pct) / 100u;
    if (th < WLB_ABS_MIN_HITS) {
        th = WLB_ABS_MIN_HITS;
    }
    return (uint8_t)((th > 255u) ? 255u : th);
}

static int is_candidate(uint16_t i, uint8_t min_hits)
{
    if (s_slot[i].hits == 0u) {
        return 0;
    }
    if (s_slot[i].hits < min_hits) {
        return 0;
    }
    return is_peak(i);
}

uint16_t wlb_cand_count(void)
{
    uint16_t i;
    uint16_t n = 0u;
    uint8_t  th = hit_threshold(s_pct);

    for (i = 0; i < FM_POINTS; i++) {
        if (is_candidate(i, th)) {
            n++;
        }
    }
    return n;
}

int wlb_cand_get(uint16_t idx, wl_cand_t *out)
{
    uint16_t i;
    uint16_t n = 0u;
    uint8_t  th = hit_threshold(s_pct);

    if (out == NULL) {
        return APP_ERR_PARAM;
    }
    for (i = 0; i < FM_POINTS; i++) {
        if (!is_candidate(i, th)) {
            continue;
        }
        if (n == idx) {
            memset(out, 0, sizeof(*out));
            out->freq      = (uint16_t)(FM_FREQ_MIN + i);
            out->hits      = s_slot[i].hits;
            out->rounds    = (uint8_t)((s_rounds > 255u) ? 255u : s_rounds);
            out->lv_min    = s_slot[i].lv_min;
            out->lv_max    = s_slot[i].lv_max;
            out->seen_day  = (s_slot[i].flags & WLB_DAY) ? 1u : 0u;
            out->seen_night = (s_slot[i].flags & WLB_NIGHT) ? 1u : 0u;
            return APP_OK;
        }
        n++;
    }
    return APP_ERR_EMPTY;
}

int wlb_commit(uint8_t min_pct, uint16_t *added)
{
    uint16_t i;
    uint16_t n = 0u;
    uint8_t  th = hit_threshold(min_pct);

    if (s_rounds < FM_WLB_MIN_ROUNDS) {
        LOG_E("only %u round(s) fed, need at least %u", s_rounds,
              FM_WLB_MIN_ROUNDS);
        return APP_ERR;
    }

    for (i = 0; i < FM_POINTS; i++) {
        uint16_t f10;
        char     name[8];

        if (!is_candidate(i, th)) {
            continue;
        }
        f10 = (uint16_t)(FM_FREQ_MIN + i);

        /* 同一个 0.2 MHz 通道（平顶两格）里如果已经有一条白名单
         * （之前建库或手动加过），先删掉那一条再写入本次候选：
         * 否则多次 COMMIT 会把 93.3 与 93.4、96.3 与 96.4 这类
         * 平顶两格都留在白名单里，删掉其中一条时邻频容差会把另一条
         * 当成合法台、导致“删了频道却不报警”。 */
        {
            uint16_t mate = (uint16_t)(FM_FREQ_MIN + ((uint16_t)(i ^ 1u)));
            if (mate != f10) {
                if (wl_find(mate) != NULL) {
                    (void)wl_del(mate);
                    LOG_I("commit: drop plateau mate %u.%u",
                          FM_FREQ_TO_MHZ(mate), FM_FREQ_FRAC(mate));
                }
            }
        }

        /* 时段默认 0-0 = 全天允许。
         * 收窄时段必须有人实测确认，否则会把"24 小时播出的合法台"
         * 在凌晨判成"夜间冒用"——这是最典型的自伤式误报。 */
        (void)memcpy(name, "AUTO", 5);
        if (wl_add(f10, s_slot[i].lv_min, s_slot[i].lv_max, 1u, 0u, 0u,
                   name) == APP_OK) {
            n++;
        }
    }

    if (added) {
        *added = n;
    }
    LOG_I("commit: %u stations from %u rounds (min_hits=%u)", n, s_rounds, th);
    return (int)n;
}

int wlb_commit_one(uint16_t f10, uint16_t *added)
{
    int i;

    if (f10 < FM_FREQ_MIN || f10 > FM_FREQ_MAX) {
        return APP_ERR_PARAM;
    }
    i = (int)(f10 - FM_FREQ_MIN);
    if (s_slot[i].hits == 0u) {
        LOG_W("%u.%u never seen, skip", FM_FREQ_TO_MHZ(f10), FM_FREQ_FRAC(f10));
        return APP_ERR_EMPTY;
    }
    if (wl_add(f10, s_slot[i].lv_min, s_slot[i].lv_max, 1u, 0u, 0u,
               "MANUAL") != APP_OK) {
        return APP_ERR;
    }
    if (added) {
        *added = 1u;
    }
    return APP_OK;
}
