/*
 * bsp_oled.c —— SSD1306 驱动（128x64 单色）
 * ============================================================================
 * 显存 1KB，按页写入。oled_clear/print 只改 RAM，oled_flush 才真正搬上屏。
 * 这样一屏的多处修改只需要一次总线占用，刷屏开销从 8 次降到 1 次。
 * ============================================================================
 */
#define LOG_TAG "OLED"

#include <stdarg.h>
#include "common.h"
#include <string.h>

#include "bsp_oled.h"
#include "hw_port.h"
#include "fmt.h"
#include "log.h"

#if FM_ENABLE_OLED

static uint8_t s_fb[OLED_PAGES][OLED_WIDTH];
static uint8_t s_ready;

/* ---------------- SSD1306 命令 ---------------- */
static const uint8_t s_init_seq[] = {
    0xAE,               /* display off        */
    0xD5, 0x80,         /* clock div          */
    0xA8, 0x3F,         /* multiplex 64       */
    0xD3, 0x00,         /* display offset     */
    0x40,               /* start line 0       */
    0x8D, 0x14,         /* charge pump on     */
    0x20, 0x00,         /* horizontal mode    */
    0xA1,               /* segment remap      */
    0xC8,               /* COM scan reverse   */
    0xDA, 0x12,         /* COM pins           */
    0x81, 0xCF,         /* contrast           */
    0xD9, 0xF1,         /* pre-charge         */
    0xDB, 0x40,         /* VCOMH              */
    0xA4,               /* resume RAM content */
    0xA6,               /* normal (not invert)*/
    0xAF                /* display on         */
};

/* 实物可能是 0x3C，也可能是 0x3D（模块背面两个 0Ω 电阻决定） */
static uint8_t s_addr = FM_OLED_ADDR;
static uint8_t s_fail_logged;      /* 失败日志只打一次（UI 任务会周期重试） */

static int cmd(uint8_t c)
{
    return hw_swi2c_write_cmd(s_addr, &c, 1u);
}

int oled_init(void)
{
    uint32_t i;

    hw_swi2c_init();
    s_ready = 0u;
    memset(s_fb, 0, sizeof(s_fb));

    /* SSD1306 上电后 VDD/VCC 稳定到能接受命令需要一点时间
     * （数据手册建议 ~100ms）；开机时 oled_init 紧跟 hw_init 调用，
     * 第一包命令经常 NACK。这里先等 80ms 再探测。 */
    hw_delay_ms(80);

    s_addr = FM_OLED_ADDR;
    if (hw_swi2c_write_cmd(s_addr, &s_init_seq[0], 1u) != 0) {
        s_addr = (uint8_t)(FM_OLED_ADDR ^ 0x01u);      /* 试 0x3D */
        if (hw_swi2c_write_cmd(s_addr, &s_init_seq[0], 1u) != 0) {
            if (!s_fail_logged) {
                uint8_t scl = 1u, sda = 1u;
                hw_swi2c_levels(&scl, &sda);
                LOG_W("no OLED at 0x%02x or 0x%02x (idle SCL=%u SDA=%u, want 1/1)",
                      FM_OLED_ADDR, s_addr, (unsigned)scl, (unsigned)sda);
                s_fail_logged = 1u;
            }
            return APP_ERR_IO;
        }
        LOG_I("OLED found at 0x%02x", s_addr);
    }
    for (i = 1; i < sizeof(s_init_seq); i++) {
        if (cmd(s_init_seq[i]) != 0) {
            LOG_W("init seq failed at %u", (unsigned)i);
            return APP_ERR_IO;
        }
    }
    s_ready = 1u;
    oled_clear();
    oled_flush();
    LOG_I("init ok");
    return APP_OK;
}

int oled_ready(void)
{
    return s_ready ? 1 : 0;
}

void oled_clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
}

void oled_flush(void)
{
    uint8_t page;
    uint8_t retry;

    if (!s_ready) {
        return;
    }
    for (page = 0; page < OLED_PAGES; page++) {
        uint8_t ok = 0u;

        /* 一页写失败就重试一次（重新给页/列地址再整页写）：
         * 线路接触/干扰导致的偶发 NACK 不该直接判死整个屏幕。 */
        for (retry = 0u; retry < 2u && !ok; retry++) {
            (void)cmd((uint8_t)(0xB0u + page));  /* 设页地址 */
            (void)cmd(0x00u);                    /* 列低 4 位 */
            (void)cmd(0x10u);                    /* 列高 4 位 */
            ok = (hw_swi2c_write(s_addr, s_fb[page], OLED_WIDTH) == 0) ? 1u : 0u;
        }
        if (!ok) {
            if (!s_fail_logged) {
                LOG_W("flush page %u failed", page);
                s_fail_logged = 1u;
            }
            s_ready = 0u;
            return;
        }
    }
    s_fail_logged = 0u;     /* 整屏都成功 → 复位“失败日志只打一次”的标志 */
}

void oled_pixel(uint8_t x, uint8_t y, int on)
{
    if (x >= OLED_WIDTH || y >= (OLED_PAGES * 8u)) {
        return;
    }
    if (on) {
        s_fb[y / 8u][x] |= (uint8_t)(1u << (y % 8u));
    } else {
        s_fb[y / 8u][x] &= (uint8_t)~(1u << (y % 8u));
    }
}

void oled_hline(uint8_t x, uint8_t y, uint8_t w, int on)
{
    while (w--) {
        oled_pixel(x++, y, on);
    }
}

/* 写一个字符：x 是起始列，page 是页号 */
static void put_char(uint8_t x, uint8_t page, char c)
{
    const uint8_t *glyph;
    uint8_t i;

    if (page >= OLED_PAGES) {
        return;
    }
    if (c < 0x20 || c > 0x7E) {
        c = '?';
    }
    glyph = oled_font6x8[(uint8_t)(c - 0x20)];
    for (i = 0; i < OLED_FONT_W; i++) {
        if ((x + i) < OLED_WIDTH) {
            s_fb[page][x + i] = glyph[i];
        }
    }
}

void oled_print(uint8_t x, uint8_t page, const char *s)
{
    if (s == NULL || !s_ready) {
        return;
    }
    while (*s && x < OLED_WIDTH) {
        put_char(x, page, *s++);
        x = (uint8_t)(x + OLED_FONT_W);
    }
}

void oled_printf(uint8_t x, uint8_t page, const char *fmt, ...)
{
    char buf[48];
    va_list ap;

    va_start(ap, fmt);
    (void)fmt_vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    oled_print(x, page, buf);
}

/* 频谱柱状图：206 个点压到 width 根柱子里，每根取区间最大值 */
void oled_bars(uint8_t x, uint8_t page, uint8_t pages_h, const uint8_t *vals,
               uint16_t n)
{
    uint16_t w = (uint16_t)(OLED_WIDTH - x);
    uint16_t col;
    uint8_t  rows = (uint8_t)(pages_h * 8u);

    if (vals == NULL || n == 0u || pages_h == 0u) {
        return;
    }
    /* 先把这块区域清掉 */
    for (col = 0; col < w; col++) {
        for (uint8_t r = 0; r < rows; r++) {
            oled_pixel((uint8_t)(x + col), (uint8_t)(page * 8u + r), 0);
        }
    }
    for (col = 0; col < w; col++) {
        uint16_t a = (uint16_t)(((uint32_t)col * n) / w);
        uint16_t b = (uint16_t)(((uint32_t)(col + 1u) * n) / w);
        uint8_t  peak = 0u;
        uint16_t i;

        if (b <= a) {
            b = (uint16_t)(a + 1u);
        }
        for (i = a; i < b && i < n; i++) {
            if (vals[i] > peak) {
                peak = vals[i];
            }
        }
        /* 0~15 映射到 rows 个像素高 */
        {
            uint8_t hgt = (uint8_t)(((uint16_t)peak * rows) / 15u);
            for (uint8_t r = 0; r < hgt; r++) {
                oled_pixel((uint8_t)(x + col),
                           (uint8_t)(page * 8u + rows - 1u - r), 1);
            }
        }
    }
}

#else   /* FM_ENABLE_OLED == 0 —— 全空实现，工程照常编译 */

int  oled_init(void) { return APP_ERR_UNSUP; }
int  oled_ready(void) { return 0; }
void oled_clear(void) { }
void oled_flush(void) { }
void oled_print(uint8_t x, uint8_t page, const char *s) { (void)x; (void)page; (void)s; }
void oled_printf(uint8_t x, uint8_t page, const char *fmt, ...) { (void)x; (void)page; (void)fmt; }
void oled_bars(uint8_t x, uint8_t page, uint8_t h, const uint8_t *v, uint16_t n)
{
    (void)x; (void)page; (void)h; (void)v; (void)n;
}
void oled_pixel(uint8_t x, uint8_t y, int on) { (void)x; (void)y; (void)on; }
void oled_hline(uint8_t x, uint8_t y, uint8_t w, int on) { (void)x; (void)y; (void)w; (void)on; }

#endif /* FM_ENABLE_OLED */
