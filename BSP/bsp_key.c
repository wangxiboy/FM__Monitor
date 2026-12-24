/*
 * bsp_key.c —— 按键扫描（轮询 + 消抖，仅短按）
 * ============================================================================
 * 状态机（每路按键独立，只有两个状态）：
 *   IDLE ─稳定按下─► DOWN ─稳定松开─► 触发一次 SHORT ─► IDLE
 *
 * 只保留短按：长按（KEY1 长打日志 / KEY2 长打白名单）用不上，已去掉；
 * 按住多久都只算一次短按，松手时触发。
 * ============================================================================
 */
#define LOG_TAG "KEY"

#include "bsp_key.h"
#include "common.h"
#include "hw_port.h"
#include "os_port.h"
#include "log.h"

#if FM_ENABLE_KEY

#define KEY_DEBOUNCE_MS   20u

typedef struct {
    uint8_t  pressed;       /* 消抖后的状态 */
    uint8_t  last_raw;
    uint32_t t_change;      /* 状态变化时刻 */
} key_ctx_t;

static key_ctx_t s_key[2];
static key_ev_t  s_evt;

int key_init(void)
{
    /* GPIO 已由 hw_init 配成上拉输入（PB0/PB1），这里只清状态 */
    uint8_t i;
    for (i = 0; i < 2u; i++) {
        s_key[i].pressed = 0u;
        s_key[i].last_raw = 1u;
        s_key[i].t_change = 0u;
    }
    s_evt = KEY_EV_NONE;
    return APP_OK;
}

key_ev_t key_get(void)
{
    key_ev_t e = s_evt;
    s_evt = KEY_EV_NONE;
    return e;
}

uint8_t key_raw_mask(void)
{
    return (uint8_t)((s_key[0].last_raw ? 0u : 1u) | (s_key[1].last_raw ? 0u : 2u));
}

static void handle(key_ctx_t *k, uint8_t raw, uint8_t idx, uint32_t now)
{
    /* raw: 1=松开 0=按下 */
    if (raw != k->last_raw) {
        k->last_raw = raw;
        k->t_change = now;
        return;
    }
    if ((now - k->t_change) < KEY_DEBOUNCE_MS) {
        return;                     /* 还在抖动窗口内 */
    }

    if (!raw && !k->pressed) {      /* 稳定按下 */
        k->pressed = 1u;
    } else if (raw && k->pressed) { /* 稳定松开 → 短按事件 */
        k->pressed = 0u;
        s_evt = (idx == 0u) ? KEY1_SHORT : KEY2_SHORT;
        LOG_D("key%u short", idx + 1u);
    }
}

void key_poll(void)
{
    uint32_t now = os_millis();
    uint8_t  m = hw_key_read();

    handle(&s_key[0], (uint8_t)((m & 1u) ? 1u : 0u), 0u, now);
    handle(&s_key[1], (uint8_t)((m & 2u) ? 1u : 0u), 1u, now);
}

#else

int      key_init(void) { return APP_OK; }
void     key_poll(void) { }
key_ev_t key_get(void) { return KEY_EV_NONE; }
uint8_t  key_raw_mask(void) { return 0u; }

#endif /* FM_ENABLE_KEY */
