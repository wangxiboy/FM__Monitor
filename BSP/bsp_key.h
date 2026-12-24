/*
 * bsp_key.h —— 按键（PB0 / PB1，低有效，内部上拉）
 * ============================================================================
 * 只在 UiTask 里调 key_poll()（约 200ms 一轮），不占用中断。
 * 20ms 采样消抖，只区分短按；事件通过 key_get() 取走（取出即清除）。
 * ============================================================================
 */
#ifndef BSP_KEY_H
#define BSP_KEY_H

#include <stdint.h>

typedef enum {
    KEY_EV_NONE = 0,
    KEY1_SHORT,     /* PB0 短按：切换显示页           */
    KEY2_SHORT,     /* PB1 短按：立即扫描一轮          */
} key_ev_t;

int      key_init(void);
void     key_poll(void);
key_ev_t key_get(void);
uint8_t  key_raw_mask(void);

#endif /* BSP_KEY_H */
