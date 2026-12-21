/*
 * hw_port.h —— 硬件访问抽象层（MCU 相关代码只允许出现在本层的实现里）
 * ============================================================================
 * 分层纪律：
 *   BSP/  只调 hw_port_xxx()，不 include 任何 stm32f10x_xxx.h
 *   MID/  只调 bsp_xxx()，连 hw_port 都不认识
 *   换 MCU（比如 F103→F407→国产 GD32）时，只重写 hw_port_stm32f1.c。
 *
 * 这一层只做"搬字节"和"数脉冲"，不做任何判断逻辑。
 * ============================================================================
 */
#ifndef HW_PORT_H
#define HW_PORT_H

#include <stdint.h>

/* 串口编号：调试口接 PC，WiFi 口接 ESP8266 */
typedef enum {
    HW_UART_DEBUG = 0,
    HW_UART_WIFI  = 1,
} hw_uart_t;

/* ADC 采样回调：在 DMA 半满/全满中断里被调用，只许做拷贝，不许 printf */
typedef void (*hw_adc_cb_t)(const uint8_t *buf, uint16_t len, void *user);

/* ------------------------------------------------------------ 初始化 */
int      hw_init(void);                 /* 时钟 72M、GPIO、外设、看门狗 */
void     hw_clock_info(uint32_t *sysclk_hz);

/* ------------------------------------------------------------ 时间 */
void     hw_delay_us(uint32_t us);      /* 忙等，微秒级，中断里也能用   */
void     hw_delay_ms(uint32_t ms);      /* 忙等（不切任务），≤50ms 用   */
uint32_t hw_cycles(void);               /* DWT 周期计数，做相对测量     */

/* ------------------------------------------------------------ 看门狗 */
void     hw_wdg_init(uint32_t timeout_ms);
void     hw_wdg_feed(void);

/* ------------------------------------------------------------ 指示灯 */
void     hw_led_run(int on);
void     hw_led_alarm(int on);

/* 读两个按键的当前电平（位图：bit0=KEY1, bit1=KEY2，1=松开）。
 * 消抖在 BSP 层做，这里只给瞬时状态。 */
uint8_t  hw_key_read(void);

/* ------------------------------------------------------------ 串口 */
int      hw_uart_write(hw_uart_t u, const uint8_t *p, uint32_t n);  /* 阻塞发送 */
int      hw_uart_write_isr(hw_uart_t u, const uint8_t *p, uint32_t n);
uint32_t hw_uart_avail(hw_uart_t u);
uint32_t hw_uart_read(hw_uart_t u, uint8_t *p, uint32_t max);
int      hw_uart_set_baud(hw_uart_t u, uint32_t baud);
void     hw_uart_flush_rx(hw_uart_t u);

/* ------------------------------------------------------------ 硬件 I2C（TEA5767） */
int      hw_i2c_write(uint8_t addr7, const uint8_t *p, uint16_t n);
int      hw_i2c_read(uint8_t addr7, uint8_t *p, uint16_t n);
int      hw_i2c_write_read(uint8_t addr7, const uint8_t *w, uint16_t wn,
                           uint8_t *r, uint16_t rn);
int      hw_i2c_probe(uint8_t addr7);
void     hw_i2c_recover(void);          /* 总线死锁恢复（发 9 个 SCL）  */

/* ------------------------------------------------------------ 软件 I2C（OLED） */
void     hw_swi2c_init(void);
int      hw_swi2c_write(uint8_t addr7, const uint8_t *p, uint16_t n);
int      hw_swi2c_write_cmd(uint8_t addr7, const uint8_t *p, uint16_t n);
/* 读 OLED 两根线当前空闲电平（1=高）。正常应有上拉读回 1；
 * 读回 0 说明线被拉死/短地/没上拉，排查接线用。 */
void     hw_swi2c_levels(uint8_t *scl_hi, uint8_t *sda_hi);

/* ------------------------------------------------------------ SPI（SD 卡） */
int      hw_spi_init(void);
int      hw_spi_xfer(const uint8_t *tx, uint8_t *rx, uint16_t n);

/* SPI 时钟慢速档：SD 卡初始化时必须先降速（≤400kHz），初始化完成再提速 */
void     hw_spi_slow(int on);
void     hw_spi_cs(int level);

/* ------------------------------------------------------------ ADC 音频 */
int      hw_adc_start(hw_adc_cb_t cb, void *user);
void     hw_adc_stop(void);

/* ------------------------------------------------------------ 内部 Flash */
int      hw_flash_erase_page(uint32_t addr);
int      hw_flash_write(uint32_t addr, const void *p, uint32_t n);
void     hw_flash_read(uint32_t addr, void *p, uint32_t n);

/* ------------------------------------------------------------ 独立看门狗状态 */
uint32_t hw_wdg_reset_cause(void);

#endif /* HW_PORT_H */
