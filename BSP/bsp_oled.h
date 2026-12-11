/*
 * bsp_oled.h —— 0.96" SSD1306 OLED（128x64，软件 I2C）
 * ============================================================================
 * 为什么用软件 I2C：OLED 刷一屏要搬 1KB 显存，占住硬件 I2C 总线约 8~10ms，
 * 而 TEA5767 正在扫描，两者共用一条总线会把调谐时序拖乱。
 * 所以 OLED 单独走 PB8/PB9 的软件模拟，物理隔离。
 *
 * 坐标系：
 *   x    0~127，从左往右
 *   page 0~7，每页 8 行像素（y 方向以页为单位，够用且省 RAM）
 * ============================================================================
 */
#ifndef BSP_OLED_H
#define BSP_OLED_H

#include <stdint.h>

#define OLED_WIDTH      128u
#define OLED_PAGES      8u
#define OLED_FONT_W     6u
#define OLED_FONT_H     8u
#define OLED_CHARS      32u     /* 每行最多显示 21 个字符（6px 宽），32 只是上限 */
#define OLED_FONT_CHARS 95u

extern const uint8_t oled_font6x8[OLED_FONT_CHARS][OLED_FONT_W];

/* 关掉 OLED 时（FM_ENABLE_OLED=0）所有接口变成空函数，调用方不用改一行 */
int  oled_init(void);
void oled_clear(void);
void oled_flush(void);

void oled_print(uint8_t x, uint8_t page, const char *s);
void oled_printf(uint8_t x, uint8_t page, const char *fmt, ...);

/* 画一排竖柱（频谱柱状图），vals 取值 0~15，自动按宽度抽稀 */
void oled_bars(uint8_t x, uint8_t page, uint8_t pages_h, const uint8_t *vals,
               uint16_t n);

void oled_pixel(uint8_t x, uint8_t y, int on);
void oled_hline(uint8_t x, uint8_t y, uint8_t w, int on);
int  oled_ready(void);

#endif /* BSP_OLED_H */
