/*
 * bsp_key.h —— 按键（PB0 / PB1，低有效，内部上拉）
 * ============================================================================
 * 只在 UiTask 里每 10~20ms 调一次 key_poll()，不占用中断。
 * 20ms 采样消抖 + 长短按区分，事件通过 key_get() 取走（取出即清除）。
 * ============================================================================
 */
#ifndef BSP_KEY_H
#define BSP_KEY_H

#include <stdint.h>

typedef enum {
    KEY_EV_NONE = 0,
    KEY1_SHORT,     /* PB0 短按：切换显示页           */
    KEY1_LONG,      /* PB0 长按 2s：重新配网 / 清缓存  */
    KEY2_SHORT,     /* PB1 短按：立即扫描一轮          */
    KEY2_LONG,      /* PB1 长按 2s：打印白名单到串口   */
} key_ev_t;

int      key_init(void);
void     key_poll(void);
key_ev_t key_get(void);
uint8_t  key_raw_mask(void);

#endif /* BSP_KEY_H */
