/*
 * mid_scan.c —— 全频段扫描实现
 * ============================================================================
 * 双缓冲 + 临界区内翻转指针：扫描任务永远写"自己那块"，判定任务读"上一块"，
 * 两边不需要互相等待，也就不可能读到半张频谱。
 *
 * 时间账（写报告要用）：
 *   单点 = 调谐(I2C ~1ms) + 驻留 20ms + 3 次读(~3ms) ≈ 24ms
 *   一轮 = 206 × 24ms ≈ 4.9s
 *   5 分钟一轮 → CPU 占用约 1.6%
 * ============================================================================
 */
#define LOG_TAG "SCAN"

#include <string.h>

#include "mid_scan.h"
#include "bsp_tea5767.h"
#include "os_port.h"
#include "log.h"

static spectrum_t s_buf[2];
static volatile uint8_t s_wr;           /* 正在写的那一块 */
static volatile uint8_t s_ready;        /* 已有一块完整数据 */
static volatile uint8_t s_busy;
static volatile uint8_t s_abort;

static volatile uint16_t s_progress;    /* 当前扫到哪个频点 */
static volatile uint32_t s_last_cost;
static uint16_t s_period_s = FM_SCAN_PERIOD_S;

/* 时间戳钩子（弱定义放下面，测试时可以替换掉） */
uint32_t mid_scan_ts_hook(void);

int mid_scan_init(void)
{
    memset(s_buf, 0, sizeof(s_buf));
    s_wr = 0u;
    s_ready = 0u;
    s_busy = 0u;
    s_abort = 0u;
    s_progress = FM_FREQ_MIN;
    s_last_cost = 0u;
    s_period_s = FM_SCAN_PERIOD_S;
    return APP_OK;
}

uint8_t mid_scan_noise_floor(const spectrum_t *s)
{
    /* 注意：这个 206 字节的临时数组如果放在栈上，AC6 (-O1) 会把它内联进
     * mid_scan_run 的栈帧，让 ScanTask 的调用链一下子多 200 多字节；
     * ScanTask 的栈只有 176 字(704B)，再加一条 LOG_W 就溢出。
     * 本函数只有 ScanTask 调用，不会有并发，所以放静态区。 */
    static uint8_t tmp[FM_POINTS];
    uint16_t i, j;
    uint8_t  v;

    if (s == NULL) {
        return 0u;
    }
    memcpy(tmp, s->rssi, FM_POINTS);

    /* 插入排序：206 个字节，开销不到 1ms，没必要为它写快排 */
    for (i = 1u; i < FM_POINTS; i++) {
        v = tmp[i];
        j = i;
        while (j > 0u && tmp[j - 1u] > v) {
            tmp[j] = tmp[j - 1u];
            j--;
        }
        tmp[j] = v;
    }
    return tmp[(uint16_t)((FM_POINTS * FM_NOISE_FLOOR_PCT) / 100u)];
}

int mid_scan_run(void)
{
    spectrum_t *s = &s_buf[s_wr];
    uint32_t t0 = os_millis();
    uint16_t f;
    uint8_t  lv;
    uint8_t  ok = 0u;

    if (s_busy) {
        return APP_ERR_BUSY;
    }
    s_busy = 1u;
    s_abort = 0u;
    s->valid = 0u;
    s->ts = mid_scan_ts_hook();

    for (f = FM_FREQ_MIN; f <= FM_FREQ_MAX; f++) {
        if (s_abort) {
            break;
        }
        s_progress = f;

        if (tea5767_measure(f, &lv) == APP_OK) {
            s->rssi[f - FM_FREQ_MIN] = lv;
            ok++;
        } else {
            s->rssi[f - FM_FREQ_MIN] = 0u;
        }
    }

    s_last_cost = os_millis() - t0;
    s_busy = 0u;

    if (ok < (FM_POINTS / 2u)) {
        LOG_W("scan aborted: only %u/%u points", ok, FM_POINTS);
        s->valid = 0u;
        return APP_ERR_TIMEOUT;
    }

    s->noise_floor = mid_scan_noise_floor(s);
    s->valid = 1u;

    /* 翻转双缓冲：临界区只有几行，绝不在里面做 I/O */
    {
        uint32_t st = os_enter_critical();
        s_wr ^= 1u;
        s_ready = 1u;
        os_exit_critical(st);
    }

    LOG_D("round done: %u pts, floor=%u, %lu ms",
          ok, s->noise_floor, (unsigned long)s_last_cost);
    return APP_OK;
}

/* 时间戳钩子：默认用系统时间，便于单元测试时替换 */
__attribute__((weak)) uint32_t mid_scan_ts_hook(void)
{
    extern uint32_t mid_time_now(void);
    return mid_time_now();
}

void mid_scan_abort(void)
{
    s_abort = 1u;
}

int mid_scan_is_busy(void)
{
    return s_busy ? 1 : 0;
}

int mid_scan_snapshot(spectrum_t *out)
{
    uint32_t st;

    if (out == NULL) {
        return APP_ERR_PARAM;
    }
    st = os_enter_critical();
    if (!s_ready) {
        os_exit_critical(st);
        return APP_ERR_EMPTY;
    }
    /* 读的是"上一块"，也就是 s_wr 取反的那块 */
    memcpy(out, &s_buf[s_wr ^ 1u], sizeof(spectrum_t));
    os_exit_critical(st);
    return APP_OK;
}

uint16_t mid_scan_progress(void)
{
    return s_progress;
}

uint32_t mid_scan_last_cost_ms(void)
{
    return s_last_cost;
}

void mid_scan_set_period(uint16_t sec)
{
    if (sec < 10u) {
        sec = 10u;
    }
    s_period_s = sec;
}

uint16_t mid_scan_period(void)
{
    return s_period_s;
}

uint8_t mid_scan_level_at(const spectrum_t *s, uint16_t f10)
{
    if (s == NULL || f10 < FM_FREQ_MIN || f10 > FM_FREQ_MAX) {
        return 0u;
    }
    return s->rssi[f10 - FM_FREQ_MIN];
}
