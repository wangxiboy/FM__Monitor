/*
 * bsp_tea5767.h —— TEA5767 FM 收音芯片驱动
 * ============================================================================
 * 这一层只回答一件事：调到某个频点，读出来的场强是几。
 * 它不知道"门限"是什么，也不知道"什么叫黑电台"——那是 MID 层的事。
 *
 * 频率单位约定：全工程统一用 0.1MHz 的整数（981 = 98.1MHz），
 * 只在换算成 PLL 那一行里变成 kHz，别在别处混用。
 * ============================================================================
 */
#ifndef BSP_TEA5767_H
#define BSP_TEA5767_H

#include <stdint.h>
#include "common.h"

/* 读回的状态字节（5 字节，语义见 TEA5767HN 数据手册 Reading registers） */
typedef struct {
    uint8_t raw[5];
    uint8_t level;      /* 0~15 场强等级                      */
    uint8_t stereo;     /* 1=检测到立体声导频                 */
    uint8_t ready;      /* 1=调谐完成                         */
    uint16_t if_count;  /* IF 计数器，越大越接近中心频率      */
} tea5767_status_t;

int     tea5767_init(void);
int     tea5767_tune(uint16_t f10);
int     tea5767_read(tea5767_status_t *st);
uint8_t tea5767_read_level(void);
uint8_t tea5767_read_if_offset(void);

/* 调谐 + 等待 + 多次采样取中值，扫频时用这一个就够 */
int     tea5767_measure(uint16_t f10, uint8_t *level);

/* kHz 粒度的细调：25kHz 复扫用，不受 0.1MHz 网格限制 */
int     tea5767_tune_khz(uint32_t f_khz);
int     tea5767_measure_khz(uint32_t f_khz, uint8_t *level);

void    tea5767_mute(int on);
void    tea5767_standby(int on);

/* 频率↔PLL 字换算（暴露出来便于单元测试和报告里画表） */
uint16_t tea5767_f10_to_pll(uint16_t f10);
uint16_t tea5767_pll_to_f10(uint16_t pll);

#endif /* BSP_TEA5767_H */
