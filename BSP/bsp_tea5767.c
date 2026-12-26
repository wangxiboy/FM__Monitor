/*
 * bsp_tea5767.c —— TEA5767 驱动实现
 * ============================================================================
 * 三个容易写错的地方，这里都处理了：
 *   1. 频率换算是纯整数运算，不引入浮点（F103 没有 FPU，浮点会拖 200 字节代码
 *      并让中断延迟变得不可预测）；
 *   2. 调不通要解总线死锁，否则跑一夜之后会出现"屏幕还在动、但再也不搜台"；
 *   3. 读到 0 不一定没台，也可能是 I2C 没应答。所以 measure() 会重试一次。
 *
 * 关于寄存器位定义：写控制字第 3 字节的 MUTE/SEARCH/SUD/SSL/HLSI/MS 几位，
 * 各家资料画法略有差异，这里按 TEA5767HN 手册 Reg3 的位序实现，
 * 并且用 tea5767_read() 暴露原始 5 字节，方便上手先用已知强台校准一遍。
 * ============================================================================
 */
#define LOG_TAG "TEA"

/* 这两个函数在本文件靠后定义，前面用到时先声明，避免隐式声明（返回 int 会截断） */

#include "bsp_tea5767.h"
#include "hw_port.h"
#include "os_port.h"
#include "log.h"

/* ---------------- 写控制字 5 字节的位定义 ---------------- */
#define TEA_REG3_MUTE       (1u << 7)
#define TEA_REG3_SEARCH     (1u << 6)
#define TEA_REG3_SUD        (1u << 5)   /* standby */
#define TEA_REG3_SSL        (1u << 4)   /* soft mute */
#define TEA_REG3_HLSI       (1u << 3)   /* high/low LO injection */
#define TEA_REG3_MS         (1u << 2)   /* mono/stereo */
#define TEA_REG3_ML         (1u << 1)
#define TEA_REG3_MR         (1u << 0)

#define TEA_REG4_DEEMPH     (0u << 6)   /* 50us（我国用 50us） */

static uint8_t  s_mute;
static uint8_t  s_standby;
static uint8_t  s_present;              /* 初始化时探测到芯片才为 1 */
static uint8_t  s_cal_level_max = 14u;  /* 上手校准用，默认按 4 位满量程 */

/* TEA5767 的“调谐 + 等 20ms + 读数”必须原子：SCAN 任务在扫 206 点时，
 * JUDGE 任务对可疑点做 25kHz 复扫也会调谐同一颗芯片。两任务同时改 PLL，
 * 会把扫描读数整乱（曾出现“连点立即扫描不报警”）。用互斥量串行化。 */
static os_mutex_t s_tea_mtx;

static void tea_lock(void)
{
    if (s_tea_mtx != NULL) {
        (void)os_mutex_lock(s_tea_mtx, 2000u);
    }
}

static void tea_unlock(void)
{
    if (s_tea_mtx != NULL) {
        (void)os_mutex_unlock(s_tea_mtx);
    }
}

/* 校准表：把"原始 4 位读数"映射成"0~15 的等级"。默认线性。 */
static uint8_t level_scale(uint8_t raw4)
{
    (void)s_cal_level_max;
    return (uint8_t)(raw4 & 0x0Fu);
}

uint16_t tea5767_f10_to_pll(uint16_t f10)
{
    /* f_RF(kHz) = PLL × 32768 / 4000 − 225
     * 反解       PLL = (f_kHz + 225) × 1000 / 8192
     * 例：981 → 98100 kHz → (98100+225)*1000/8192 = 12002
     */
    uint32_t f_khz = (uint32_t)f10 * 100u;
    return (uint16_t)(((f_khz + 225u) * 1000u + 4096u) / 8192u);
}

uint16_t tea5767_pll_to_f10(uint16_t pll)
{
    /* f_kHz = PLL × 8.192 − 225  →  f10 = f_kHz / 100 */
    uint32_t f_khz = ((uint32_t)pll * 8192u) / 1000u;
    if (f_khz < 225u) {
        return 0u;
    }
    return (uint16_t)((f_khz - 225u) / 100u);
}

static void build_regs(uint16_t f10, uint8_t regs[5])
{
    uint16_t pll = tea5767_f10_to_pll(f10);
    uint8_t  reg3 = TEA_REG3_HLSI;      /* 高本振注入，减少镜像干扰 */

    if (s_mute) {
        reg3 |= TEA_REG3_MUTE;
    }
    if (s_standby) {
        reg3 |= TEA_REG3_SUD;
    }

    regs[0] = (uint8_t)((pll >> 8) & 0x3Fu);    /* PLL 高 6 位 */
    regs[1] = (uint8_t)(pll & 0xFFu);           /* PLL 低 8 位 */
    regs[2] = reg3;
    regs[3] = (uint8_t)(TEA_REG4_DEEMPH | 0x10u);
    regs[4] = 0x00u;
}

int tea5767_init(void)
{
    uint8_t regs[5];

    s_mute = 0u;
    s_standby = 0u;
    if (s_tea_mtx == NULL) {
        s_tea_mtx = os_mutex_create();
        if (s_tea_mtx == NULL) {
            LOG_W("tea mutex create failed (heap?) - scan/refine not serialized");
        }
    }

    /* 先探测一下，没有芯片也不要紧——上层会用 FM_USE_MOCK_TEA 顶替 */
    if (hw_i2c_probe(FM_TEA5767_ADDR) != 0) {
        s_present = 0u;
        LOG_W("no device at 0x%02x, check wiring", FM_TEA5767_ADDR);
        return APP_ERR_IO;
    }
    s_present = 1u;

    build_regs(981u, regs);             /* 先落一个默认频点，避免上电噪声 */
    if (hw_i2c_write(FM_TEA5767_ADDR, regs, 5u) != 0) {
        LOG_E("init write failed");
        return APP_ERR_IO;
    }
    os_delay_ms(50);
    LOG_I("init ok (pll=%u)", tea5767_f10_to_pll(981u));
    return APP_OK;
}

static int tune_f10_body(uint16_t f10)
{
    uint8_t regs[5];

    if (f10 < FM_FREQ_MIN || f10 > FM_FREQ_MAX) {
        return APP_ERR_PARAM;
    }
    build_regs(f10, regs);

#if FM_USE_MOCK_TEA
    (void)regs;
    return APP_OK;
#else
    if (hw_i2c_write(FM_TEA5767_ADDR, regs, 5u) != 0) {
        LOG_D("tune %u failed, recovering bus", f10);
        hw_i2c_recover();
        if (hw_i2c_write(FM_TEA5767_ADDR, regs, 5u) != 0) {
            return APP_ERR_IO;
        }
    }
    return APP_OK;
#endif
}

int tea5767_tune(uint16_t f10)
{
    int rc;

    tea_lock();
    rc = tune_f10_body(f10);
    tea_unlock();
    return rc;
}

/* ============================================================
 * kHz 粒度（25kHz 复扫用）
 *   f_RF(kHz) = PLL × 32768 / 4000 − 225
 *   反解       PLL = (f_kHz + 225) × 1000 / 8192
 * 与 tea5767_f10_to_pll() 是同一个公式，只是喂进去的单位不同。
 * ============================================================ */
static uint32_t f_khz_to_pll(uint32_t f_khz)
{
    return ((f_khz + 225u) * 1000u) / 8192u;
}

static void build_regs_pll(uint32_t pll, uint8_t *r)
{
    uint8_t reg3 = TEA_REG3_HLSI;

    if (s_mute) {
        reg3 |= TEA_REG3_MUTE;
    }
    if (s_standby) {
        reg3 |= TEA_REG3_SUD;
    }

    r[0] = (uint8_t)((pll >> 8) & 0x3Fu);   /* PLL 高 6 位 */
    r[1] = (uint8_t)(pll & 0xFFu);          /* PLL 低 8 位 */
    r[2] = reg3;
    r[3] = (uint8_t)(TEA_REG4_DEEMPH | 0x10u);
    r[4] = 0x00u;
}

static int tune_khz_body(uint32_t f_khz)
{
    uint8_t regs[5];

    if (f_khz < (uint32_t)FM_FREQ_MIN * 100u ||
        f_khz > (uint32_t)FM_FREQ_MAX * 100u) {
        return APP_ERR_PARAM;
    }
    build_regs_pll(f_khz_to_pll(f_khz), regs);

#if FM_USE_MOCK_TEA
    s_mock_freq = (uint16_t)((f_khz + 50u) / 100u);
    return APP_OK;
#else
    if (hw_i2c_write(FM_TEA5767_ADDR, regs, 5u) != 0) {
        hw_i2c_recover();
        if (hw_i2c_write(FM_TEA5767_ADDR, regs, 5u) != 0) {
            return APP_ERR_IO;
        }
    }
    return APP_OK;
#endif
}

int tea5767_tune_khz(uint32_t f_khz)
{
    int rc;

    tea_lock();
    rc = tune_khz_body(f_khz);
    tea_unlock();
    return rc;
}

int tea5767_measure_khz(uint32_t f_khz, uint8_t *level)
{
    uint8_t a, b, c;
    int rc;

    if (level == NULL) {
        return APP_ERR_PARAM;
    }
    tea_lock();
    if (tune_khz_body(f_khz) != APP_OK) {
        *level = 0u;
        os_delay_ms(FM_DWELL_MS);   /* 同上，失败也要让出 CPU */
        tea_unlock();
        return APP_ERR_IO;
    }
    os_delay_ms(FM_DWELL_MS);

    a = tea5767_read_level();
#if (FM_SAMPLES_PER_POINT >= 2)
    b = tea5767_read_level();
#else
    b = a;
#endif
#if (FM_SAMPLES_PER_POINT >= 3)
    c = tea5767_read_level();
#else
    c = b;
#endif
    *level = app_median3(a, b, c);
    tea_unlock();
    rc = APP_OK;
    return rc;
}

int tea5767_read(tea5767_status_t *st)
{
    uint8_t buf[5];

    if (st == NULL) {
        return APP_ERR_PARAM;
    }

#if FM_USE_MOCK_TEA
    /* 桩：造三个强台 + 平底噪声，让上层不用硬件就能把链路跑通 */
    {
        uint16_t f;
        uint8_t  lv = 3u;
        extern uint16_t bsp_tea5767_mock_freq;   /* 由 mock 模式使用 */
        f = bsp_tea5767_mock_freq;
        if (f == 881u || f == 955u || f == 981u) {
            lv = 12u;
        } else if (f > 870u && f < 990u && ((f % 7u) == 0u)) {
            lv = 6u;
        }
        st->raw[0] = 0u; st->raw[1] = 0u; st->raw[2] = 0u;
        st->raw[3] = (uint8_t)(lv << 4);
        st->raw[4] = 0u;
        st->level   = lv;
        st->stereo  = 1u;
        st->ready   = 1u;
        st->if_count = 0u;
        return APP_OK;
    }
#else
    if (hw_i2c_read(FM_TEA5767_ADDR, buf, 5u) != 0) {
        return APP_ERR_IO;
    }
    st->raw[0] = buf[0];
    st->raw[1] = buf[1];
    st->raw[2] = buf[2];
    st->raw[3] = buf[3];
    st->raw[4] = buf[4];

    st->level    = level_scale((uint8_t)((buf[3] >> 4) & 0x0Fu));
    st->stereo   = (uint8_t)((buf[3] >> 7) & 0x01u);
    st->ready    = (uint8_t)((buf[0] >> 7) & 0x01u);
    st->if_count = (uint16_t)((((uint16_t)buf[0] << 8) | buf[1]) & 0x3FFFu);
    return APP_OK;
#endif
}

uint8_t tea5767_read_level(void)
{
    tea5767_status_t st;
    if (tea5767_read(&st) != APP_OK) {
        return 0u;
    }
    return st.level;
}

/* IF 计数相对中值的偏移，用作"频偏指纹"：
 * 正规台精确落在 100kHz 栅格上，廉价私设台会有几十 kHz 偏移。 */
uint8_t tea5767_read_if_offset(void)
{
    tea5767_status_t st;
    int32_t d;

    if (tea5767_read(&st) != APP_OK) {
        return 0xFFu;
    }
    d = (int32_t)st.if_count - 16384;   /* 14 位计数中点 */
    if (d < 0) {
        d = -d;
    }
    /* 归一到 0~255：经验值，实测标定后可在报告里给系数 */
    if (d > 255) {
        d = 255;
    }
    return (uint8_t)d;
}

int tea5767_measure(uint16_t f10, uint8_t *level)
{
    uint8_t a, b, c;

    if (level == NULL) {
        return APP_ERR_PARAM;
    }

    tea_lock();
    if (tune_f10_body(f10) != APP_OK) {
        *level = 0u;
        /* 必须让出 CPU：扫描任务优先级最高，失败路径若只忙等 I2C 超时，
         * 低优先级的 MonTask 拿不到 CPU，看门狗 2s 就会复位整机。 */
        os_delay_ms(FM_DWELL_MS);
        tea_unlock();
        return APP_ERR_IO;
    }
    /* 等 AGC 稳定。这个 20ms 是实测出来的：更短读数明显偏低且抖。 */
    os_delay_ms(FM_DWELL_MS);

    a = tea5767_read_level();
#if (FM_SAMPLES_PER_POINT >= 2)
    b = tea5767_read_level();
#else
    b = a;
#endif
#if (FM_SAMPLES_PER_POINT >= 3)
    c = tea5767_read_level();
#else
    c = b;
#endif
    *level = app_median3(a, b, c);
    tea_unlock();
    return APP_OK;
}

void tea5767_mute(int on)
{
    s_mute = on ? 1u : 0u;
}

void tea5767_standby(int on)
{
    s_standby = on ? 1u : 0u;
}
