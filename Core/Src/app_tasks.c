/*
 * app_tasks.c —— 任务层：六个任务，只做调度不做算法
 * ============================================================================
 *             ┌──────────┐   EVT_SWEEP_DONE   ┌───────────┐
 *  周期/命令 →│ ScanTask │ ─────────────────► │ JudgeTask │
 *             └──────────┘                    └─────┬─────┘
 *                                                   │ 告警
 *                              ┌────────────────────┼──────────────┐
 *                              ▼                    ▼              ▼
 *                        log_ring 写本地      NetTask 上报     AudioTask 取证
 *
 *   UiTask   ：200ms 刷 OLED、扫按键、跑串口命令行
 *   MonTask  ：1s 喂狗、打印统计、检查其它任务心跳
 *
 * 纪律：
 *   1. 任务函数里不许出现 while 忙等，全部用 os_delay / os_event_wait；
 *   2. 队列发送一律带超时，超时就丢并计数，不许无限等；
 *   3. 每个任务进来先置心跳，MonTask 发现 30s 没动就打印告警。
 * ============================================================================
 */
#define LOG_TAG "APP"

#include <string.h>

#include "app.h"
#include "app_config.h"
#include "common.h"
#include "os_port.h"
#include "hw_port.h"
#include "log.h"

/* BSP */
#include "bsp_tea5767.h"
#include "bsp_flash.h"
#include "bsp_oled.h"
#include "bsp_key.h"
#if FM_ENABLE_AUDIO
#include "bsp_audio.h"
#endif
#include "bsp_esp8266.h"

/* MID */
#include "mid_scan.h"
#include "mid_judge.h"
#include "mid_alarm.h"
#include "mid_station_db.h"
#include "mid_log_ring.h"
#include "mid_time.h"
#include "mid_net_at.h"
#include "mid_wl_build.h"

/* ------------------------------------------------------------ 同步对象 */
static os_event_t s_evt;
#if FM_ENABLE_AUDIO
static os_queue_t s_alarm_q;   /* 只有启用音频取证才需要告警队列 */
#endif
static os_queue_t s_cmd_q;

/* ------------------------------------------------------------ 任务句柄 */
static os_task_t s_t_scan;
static os_task_t s_t_judge;
static os_task_t s_t_net;
#if FM_ENABLE_AUDIO
static os_task_t s_t_audio;
#endif
static os_task_t s_t_ui;
static os_task_t s_t_mon;

/* ------------------------------------------------------------ 共享状态 */
static spectrum_t       s_cur_spec;      /* 最近一轮快照 */
static volatile uint8_t s_have_spec;
static alarm_t          s_last_alarm;
static volatile uint8_t s_have_alarm;
static volatile uint8_t s_ui_page;
static volatile uint16_t s_listen_f10;    /* “听台”模式停在哪个频点(0=关) */
static volatile uint8_t  s_scan_req;      /* 未消费的“立即扫一轮”请求数 */
static uint32_t         s_page_ms;        /* 本页开始显示的时刻（自动翻页用） */
static uint16_t         s_alarm_seen_seq; /* 上一次已经自动切过去看过的告警 seq */
static volatile uint32_t s_hb[6];        /* 各任务心跳计数 */
static volatile uint8_t  s_mode = FM_MODE_BUILD;   /* 上电默认建库期 */

enum { HB_SCAN = 0, HB_JUDGE, HB_NET, HB_AUDIO, HB_UI, HB_MON };

static void emit_to_net(const char *line);
static uint8_t s_rpt_lines;
static void cmd_drain(void);

/* ============================================================ 扫描任务 */
static void task_scan(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t period_ms = (uint32_t)mid_scan_period() * 1000u;

        /* “听台”模式：调谐停在 s_listen_f10 不动（见 app_listen_start），
         * 自动扫描暂时让位，否则 206 次调谐会把声音扫没了。 */
        if (s_listen_f10 != 0u) {
            os_delay_ms(200);
            continue;
        }

        s_hb[HB_SCAN]++;
        /* “立即扫描”请求用计数器排队（事件位只是唤醒用）：
         * 事件位是 0/1，连点几次会合并成 1 次（之前点 3 次只扫 2 轮的原因）；
         * 计数器保证点几次就补扫几轮，不管点击间隔多短。 */
        if (s_scan_req > 0u) {
            s_scan_req--;
            os_event_clear(s_evt, EVT_SCAN_REQ);
        } else {
            /* 等"立即扫描"命令；超时了也照样扫一轮（这就是周期扫描） */
            (void)os_event_wait(s_evt, EVT_SCAN_REQ, 0, 1, period_ms);
            if (s_scan_req > 0u) {
                s_scan_req--;
            }
        }

        if (s_listen_f10 != 0u) {
            continue;                   /* 等待期间被切到听台了 */
        }

        if (mid_scan_run() == APP_OK) {
            if (mid_scan_snapshot(&s_cur_spec) == APP_OK) {
                s_have_spec = 1u;
            }
            os_event_set(s_evt, EVT_SWEEP_DONE);
        } else {
            LOG_W("scan round failed");
            os_delay_ms(1000);
        }
    }
}

/* ============================================================ 判定任务 */
static void task_judge(void *arg)
{
    spectrum_t spec;
    alarm_t    list[4];
    uint8_t    n;
    uint8_t    i;

    (void)arg;
    for (;;) {
        s_hb[HB_JUDGE]++;
        (void)os_event_wait(s_evt, EVT_SWEEP_DONE, 1, 1, OS_WAIT_FOREVER);

        if (mid_scan_snapshot(&spec) != APP_OK) {
            continue;
        }

        /* ---------- 建库模式：只统计候选台，一条告警都不产生 ---------- */
        if (s_mode == FM_MODE_BUILD) {
            (void)wlb_feed(&spec);
            if ((wlb_rounds() % 10u) == 0u) {
                LOG_I("[BUILD] %u rounds collected, %u candidate(s) so far",
                      wlb_rounds(), wlb_cand_count());
            }
            continue;
        }

        /* ---------- 监测模式：正常判定 ---------- */
        n = mid_judge_round(&spec, list, (uint8_t)ARRAY_LEN(list));

        for (i = 0; i < n; i++) {
            s_last_alarm = list[i];
            s_have_alarm = 1u;

            /* 告警要擦写 Flash（日志环 20~40ms/页）并同步发一帧网络数据，
             * 整段可能占用几百毫秒；判定任务优先级比喂狗的 MON 高，
             * 这里显式喂一次狗，避免 MonTask 被抢占太久导致 IWDG 复位。 */
            os_wdg_feed();

            /* 两路落地：本地日志（掉电不丢）、网络（断了会缓存）；
             * 音频取证未启用（FM_ENABLE_AUDIO=0），不再有取证任务/队列。 */
            (void)log_ring_append(&list[i]);
            os_wdg_feed();
            (void)net_send_alarm(&list[i]);
            os_wdg_feed();
#if FM_ENABLE_AUDIO
            (void)os_queue_put(s_alarm_q, &list[i], 0u);
#endif
        }
        if (n) {
            /* 告警灯：只要有频点还处于 ALARM 状态就亮；全部 CLOSED（信号消失）
             * 就灭——否则恢复后灯会一直亮着。 */
            uint16_t f;
            uint8_t any_alarm = 0u;
            for (f = FM_FREQ_MIN; f <= FM_FREQ_MAX; f++) {
                if (alarm_state_at(f) == ALARM_ST_ALARM) {
                    any_alarm = 1u;
                    break;
                }
            }
            hw_led_alarm(any_alarm);
            LOG_I("alarm handled: ring=%u record(s), active=%u",
                  log_ring_count(), (unsigned)any_alarm);
            os_event_set(s_evt, EVT_ALARM_NEW);
        }
    }
}

/* ============================================================ 网络任务 */
static void task_net(void *arg)
{
    (void)arg;
    for (;;) {
        s_hb[HB_NET]++;
        net_poll();                         /* 内部推进 AT 状态机，非阻塞 */
        os_delay_ms(FM_TASK_NET_TICK_MS);
    }
}

/* ============================================================ 取证任务 */
#if FM_ENABLE_AUDIO
static void task_audio(void *arg)
{
    (void)arg;
    for (;;) {
        alarm_t a;
        s_hb[HB_AUDIO]++;

        if (os_queue_get(s_alarm_q, &a, 1000u) == 0) {
            /* 收到告警：录一段。音频关闭时这里只是个占位，保证队列不堵。 */
            if (audio_start(NULL) == APP_OK) {
                os_delay_ms(FM_AUDIO_SECONDS * 1000u);
                audio_stop();
                LOG_I("evidence captured for %u.%u MHz", FM_FREQ_TO_MHZ(a.freq),
                      FM_FREQ_FRAC(a.freq));
            } else {
                /* 音频关闭（FM_ENABLE_AUDIO=0）时不要谎报“已取证” */
                LOG_D("audio disabled, skip evidence for %u.%u MHz",
                      FM_FREQ_TO_MHZ(a.freq), FM_FREQ_FRAC(a.freq));
            }
        }
    }
}
#endif /* FM_ENABLE_AUDIO */

/* ============================================================ 界面任务 */
static void ui_render(void)
{
    char tbuf[24];

    if (!oled_ready()) {
        return;
    }
    oled_clear();

    if (s_ui_page == 0u) {
        mid_time_str(tbuf, sizeof(tbuf));
        oled_print(0u, 0u, "FM MONITOR v1.0  1/3");
        oled_printf(0u, 1u, "T:%s", tbuf);
        if (s_have_spec) {
            oled_printf(0u, 2u, "floor:%2u  pts:%3u", s_cur_spec.noise_floor,
                        (unsigned)FM_POINTS);
            if (s_listen_f10 != 0u) {
                oled_printf(0u, 3u, "LISTEN %u.%u MHz",
                            FM_FREQ_TO_MHZ(s_listen_f10),
                            FM_FREQ_FRAC(s_listen_f10));
            } else {
                oled_printf(0u, 3u, "scan %u.%u MHz",
                            FM_FREQ_TO_MHZ(mid_scan_progress()),
                            FM_FREQ_FRAC(mid_scan_progress()));
            }
            oled_printf(0u, 4u, "cost:%lu ms", (unsigned long)mid_scan_last_cost_ms());
        } else {
            oled_print(0u, 2u, "scanning ...");
        }
        oled_printf(0u, 5u, "net:%s", net_state_str());
        oled_printf(0u, 6u, "log:%u/%u", log_ring_count(),
                    log_ring_capacity());
        oled_printf(0u, 7u, "up:%lus  wl:%u", (unsigned long)os_uptime_s(),
                    wl_count());
    } else if (s_ui_page == 1u) {
        /* 标题里的 #N 是扫描轮数：每完成一轮 +1，肉眼能看出“图更新过了”；
         * 扫描进行中再画一条随进度移动的竖线（黑线切过柱子），
         * 这样即使频谱本身变化不大，也能看到它在动/在扫。 */
        oled_printf(0u, 0u, "SPECTRUM 2/3 #%lu", (unsigned long)s_hb[HB_SCAN]);
        if (s_have_spec) {
            oled_bars(0u, 1u, 7u, s_cur_spec.rssi, FM_POINTS);
            {
                uint16_t prog = mid_scan_progress();
                if (prog >= FM_FREQ_MIN && prog <= FM_FREQ_MAX) {
                    uint8_t col = (uint8_t)(((uint32_t)(prog - FM_FREQ_MIN) *
                                             OLED_WIDTH) / FM_POINTS);
                    uint8_t y;
                    for (y = 8u; y < 64u; y++) {
                        oled_pixel(col, y, 0);
                    }
                }
            }
        } else {
            oled_print(0u, 3u, "no data yet");
        }
    } else {
        oled_print(0u, 0u, "LAST ALARM  3/3");
        if (s_have_alarm) {
            oled_printf(0u, 2u, "freq %u.%u MHz",
                        FM_FREQ_TO_MHZ(s_last_alarm.freq),
                        FM_FREQ_FRAC(s_last_alarm.freq));
            oled_printf(0u, 3u, "rssi %u  score %u", s_last_alarm.rssi,
                        s_last_alarm.score);
            oled_printf(0u, 4u, "reason 0x%02X", s_last_alarm.reason);
            oled_printf(0u, 5u, "seq %u", s_last_alarm.seq);
        } else {
            oled_print(0u, 3u, "none");
        }
        oled_printf(0u, 7u, "net:%s", net_state_str());
    }
    /* 整屏 1KB 走软 I²C 要 ~180ms（5us 延时下）；每 200ms tick 都刷会让
     * UI 任务一圈拖到 ~400ms，导致按键轮询变慢、短按可能被漏掉（KEY2 按了
     * 没反应的现象）。这里把刷屏限到 500ms 一次，按键/串口轮询恢复 ~200ms
     * 一圈；示数变化本来就是秒级，屏幕看不出变慢。 */
    {
        static uint32_t last_flush_ms;
        uint32_t now_ms = os_millis();
        if ((now_ms - last_flush_ms) >= 500u) {
            last_flush_ms = now_ms;
            oled_flush();
        }
    }
}

static void ui_on_key(key_ev_t ev)
{
    switch (ev) {
    case KEY1_SHORT:
        s_ui_page = (uint8_t)((s_ui_page + 1u) % 3u);
        s_page_ms = os_millis();
        break;
    case KEY2_SHORT:
        app_request_scan();
        LOG_I("key2: scan now");
        break;
    default:
        break;
    }
}

static void task_ui(void *arg)
{
    uint16_t retry = 0u;

    (void)arg;
    for (;;) {
        s_hb[HB_UI]++;
        key_poll();
        {
            /* 按键调试：电平变化就打一行（按下/松开各一次），
             * 用来判断"按了没反应"是电平没变（接线）还是事件没触发（软件）。 */
            static uint8_t last_mask;
            uint8_t m = key_raw_mask();
            if (m != last_mask) {
                last_mask = m;
                LOG_I("key raw mask -> %u (bit0=PB0/KEY1 bit1=PB1/KEY2, 1=pressed)",
                      (unsigned)m);
            }
        }
        {
            key_ev_t ev = key_get();
            if (ev != KEY_EV_NONE) {
                ui_on_key(ev);
            }
        }
        app_console_poll();

        /* 翻页只由 KEY1 短按控制（按键已修好，不再自动轮播）；
         * 只有“出现新告警”时会自动跳到第 3 页（告警页）给操作员看一次。 */
        {
            uint32_t now = os_millis();
            if (s_have_alarm && s_last_alarm.seq != s_alarm_seen_seq) {
                s_alarm_seen_seq = s_last_alarm.seq;
                s_ui_page = 2u;
                s_page_ms = now;
            }
        }

        /* OLED 没认出来时每 5 秒重试一次（200ms × 25）：
         * 线接触不良/热插拔后不用重启，接好就自动亮。 */
        if (!oled_ready()) {
            if (++retry >= 25u) {
                retry = 0u;
                (void)oled_init();
            }
        } else {
            retry = 0u;
        }

        ui_render();
        os_delay_ms(FM_TASK_UI_TICK_MS);
    }
}

/* ============================================================ 监控任务 */
static void task_mon(void *arg)
{
    uint32_t last_report = 0u;
    uint8_t  led = 0u;

    (void)arg;
    for (;;) {
        uint32_t now = os_millis();
        s_hb[HB_MON]++;

        /* 命令队列在这个任务里统一消费（串口命令和网络命令都走这里） */
        cmd_drain();

        os_wdg_feed();
        led = (uint8_t)(1u - led);
        hw_led_run(led);

        if ((now - last_report) >= 30000u) {
            last_report = now;
            LOG_I("hb scan=%lu judge=%lu net=%lu ui=%lu | heap free=%lu",
                  (unsigned long)s_hb[HB_SCAN], (unsigned long)s_hb[HB_JUDGE],
                  (unsigned long)s_hb[HB_NET], (unsigned long)s_hb[HB_UI],
                  (unsigned long)os_heap_free());
            LOG_I("stack free: scan=%lu judge=%lu net=%lu ui=%lu (words)",
                  (unsigned long)os_task_stack_free(s_t_scan),
                  (unsigned long)os_task_stack_free(s_t_judge),
                  (unsigned long)os_task_stack_free(s_t_net),
                  (unsigned long)os_task_stack_free(s_t_ui));
        }
        os_delay_ms(FM_TASK_MON_TICK_MS);
    }
}

/* ============================================================ 对外接口 */
void app_request_scan(void)
{
    s_listen_f10 = 0u;              /* 主动扫描 = 退出“听台” */
    if (s_scan_req < 200u) {
        s_scan_req++;               /* 计数排队：点几次补扫几轮 */
    }
    if (s_evt) {
        os_event_set(s_evt, EVT_SCAN_REQ);
    }
}

/* ---- “听台”模式（演示用）：让 TEA5767 停在某个台、暂停自动扫描 ----
 * 用法：串口敲 TUNE 934 → 停在 93.4MHz，耳机插 TEA5767 的 LOUT/ROUT 就能听到；
 *       再敲 TUNE 0 或 SCAN 退出，回到自动扫描。 */
int app_listen_start(uint16_t f10)
{
    uint32_t t0;

    if (f10 < FM_FREQ_MIN || f10 > FM_FREQ_MAX) {
        return APP_ERR_PARAM;
    }

    /* 先置标志（SCAN 任务看到后会暂停），再中止正在进行的这一轮，
     * 等它退出扫描（最多 2 秒，一轮最长 4.5 s，abort 后很快返回），
     * 最后才调谐——避免两个任务同时操作 TEA5767 的 I2C。 */
    s_listen_f10 = f10;
    mid_scan_abort();
    t0 = os_millis();
    while (mid_scan_is_busy() && (os_millis() - t0) < 2000u) {
        os_delay_ms(10);
    }

    if (tea5767_tune(f10) != APP_OK) {
        s_listen_f10 = 0u;
        LOG_E("TUNE %u.%u failed", FM_FREQ_TO_MHZ(f10), FM_FREQ_FRAC(f10));
        return APP_ERR_IO;
    }
    LOG_I("LISTEN %u.%u MHz (TUNE 0 or SCAN to exit)",
          FM_FREQ_TO_MHZ(f10), FM_FREQ_FRAC(f10));
    return APP_OK;
}

void app_listen_stop(void)
{
    if (s_listen_f10 != 0u) {
        s_listen_f10 = 0u;
        LOG_I("listen stopped, back to auto scan");
    }
}

uint16_t app_listen_freq(void)
{
    return s_listen_f10;
}

int app_post_cmd(const cmd_t *c)
{
    if (s_cmd_q == NULL || c == NULL) {
        return APP_ERR;
    }
    return (os_queue_put(s_cmd_q, c, 0u) == 0) ? APP_OK : APP_ERR_BUSY;
}

uint8_t app_mode(void)
{
    return s_mode;
}

spectrum_t *app_peek_spectrum(void)
{
    return s_have_spec ? &s_cur_spec : NULL;
}

/* 命令分发：串口与网络共用 */
static void handle_cmd(const cmd_t *c)
{
    switch (c->cmd) {
    case CMD_SCAN_NOW:
        app_request_scan();
        break;
    case CMD_SET_THR:
        mid_judge_set_threshold(c->arg8);
        LOG_I("threshold -> %u", c->arg8);
        break;
    case CMD_SET_HITS:
        alarm_set_hit_needed(c->arg8);
        LOG_I("hits needed -> %u", alarm_hit_needed());
        break;
    case CMD_SET_PERIOD:
        mid_scan_set_period(c->arg16);
        LOG_I("scan period -> %u s", c->arg16);
        /* 扫描任务此刻可能还在按旧的周期（比如 300s）阻塞等待，
         * 立刻唤醒它扫一轮；下一轮起就按新周期走了。 */
        app_request_scan();
        break;
    case CMD_WL_ADD: {
        uint8_t lo = (uint8_t)((c->arg8 >> 4) & 0x0Fu);
        uint8_t hi = (uint8_t)(c->arg8 & 0x0Fu);
        if (lo == 0u) {
            lo = 4u;
        }
        if (hi == 0u) {
            hi = 15u;
        }
        (void)wl_add(c->arg16, lo, hi, 1u, 6u, 24u, NULL);
        (void)db_save();
        LOG_I("wl add %u.%u", FM_FREQ_TO_MHZ(c->arg16), FM_FREQ_FRAC(c->arg16));
        break;
    }
    case CMD_WL_DEL:
        (void)wl_del(c->arg16);
        (void)db_save();
        LOG_I("wl del %u.%u", FM_FREQ_TO_MHZ(c->arg16), FM_FREQ_FRAC(c->arg16));
        break;
    case CMD_REPORT_NOW:
        net_request_spec();
        break;
    case CMD_BUILD_MODE:
        (void)wlb_reset();
        s_mode = FM_MODE_BUILD;
        (void)db_mode_set(FM_MODE_BUILD);
        LOG_I("BUILD mode: alarms off, statistics cleared");
        break;
    case CMD_COMMIT_WL: {
        uint16_t added = 0u;
        uint8_t  pct = (c->arg8 >= 10u) ? c->arg8 : FM_WLB_MIN_HITS_PCT;
        int      rc = wlb_commit(pct, &added);

        /* 约定：wlb_commit 返回"写进白名单的条数"，<0 才是失败 */
        if (rc > 0) {
            s_mode = FM_MODE_MONITOR;
            (void)db_mode_set(FM_MODE_MONITOR);
            LOG_I("committed %u station(s), now MONITOR mode", added);
        } else {
            LOG_W("commit failed: rc=%d (need more rounds or lower pct?)", rc);
        }
        break;
    }
    case CMD_MONITOR_MODE:
        if (wl_count() == 0u) {
            LOG_W("MONITOR refused: whitelist empty (build first)");
        } else {
            s_mode = FM_MODE_MONITOR;
            (void)db_mode_set(FM_MODE_MONITOR);
            LOG_I("mode -> MONITOR, wl %u entries", wl_count());
        }
        break;
    case CMD_WL_SAVE:
        (void)db_save();
        break;
    case CMD_WL_CLEAR:
        wl_clear();
        (void)db_save();
        s_mode = FM_MODE_BUILD;
        LOG_I("whitelist cleared by host");
        break;
    case CMD_SET_TIME:
        (void)mid_time_set_unix(c->ts);
        break;
    case CMD_GET_STATUS:
        LOG_D("host requested STATUS report");
        s_rpt_lines = 0u;
        app_report_status(emit_to_net);
        break;
    case CMD_GET_CAND:
        if (c->arg8) {
            wlb_set_pct(c->arg8);
        }
        LOG_D("host requested CAND report");
        s_rpt_lines = 0u;
        app_report_candidates(emit_to_net);
        break;
    case CMD_WL_LIST:
        LOG_D("host requested whitelist");
        s_rpt_lines = 0u;
        app_report_whitelist(emit_to_net);
        break;
    default:
        break;
    }
}

/* 网络收到的命令统一投递到命令队列，和串口走同一条路径 */
static void on_net_cmd(const cmd_t *c)
{
    (void)app_post_cmd(c);
}

/* 把报告的一行通过网络发出去（TXT 帧） */
/* 一次报告最多往 TXT 队列塞 19 行（队列深度 20）。
 * 超出的部分不发——header 里的总数仍然是对的，串口 CAND/WL 能看全量。 */
static void emit_to_net(const char *line)
{
    if (s_rpt_lines < 19u) {
        (void)net_send_text(line);
        s_rpt_lines++;
    }
}

static void cmd_drain(void)
{
    cmd_t c;
    while (os_queue_get(s_cmd_q, &c, 0u) == 0) {
        handle_cmd(&c);
    }
}

/* ============================================================ 初始化 */
int app_self_test(void)
{
    db_selftest_t dbs;
    uint32_t wdg_cause;

    LOG_I("---- self test ----");
    LOG_I("TEA5767 @0x%02X : %s", FM_TEA5767_ADDR,
          (hw_i2c_probe(FM_TEA5767_ADDR) == 0) ? "OK" : "NOT FOUND");
#if FM_ENABLE_OLED
    LOG_I("OLED    @0x%02X : probing on soft I2C", FM_OLED_ADDR);
#endif
    wdg_cause = hw_wdg_reset_cause();   /* 读一次就会清标志，存下来后面接着用 */
    LOG_I("watchdog reset cause: 0x%02lX", (unsigned long)wdg_cause);

    (void)db_init();
    db_selftest(&dbs);
    LOG_I("whitelist: %u entries, page A(seq=%lu,cnt=%u,ok=%u) "
          "B(seq=%lu,cnt=%u,ok=%u)",
          wl_count(),
          (unsigned long)dbs.page_a_seq, dbs.page_a_cnt, dbs.page_a_ok,
          (unsigned long)dbs.page_b_seq, dbs.page_b_cnt, dbs.page_b_ok);

    {
        log_ring_stat_t ls;
        log_ring_stat(&ls);
        LOG_I("log ring: %u records, %u pages used",
              log_ring_count(), ls.pages_used);
    }
    LOG_I("--------------------");
    #if FM_ENABLE_WDG
    /* 看门狗放在最后启用：前面任何一步卡住，都能立刻复位，而不是带着半死状态跑 */
    {
        hw_wdg_init(FM_WDG_TIMEOUT_MS);
        LOG_I("watchdog enabled (%u ms), last reset cause=0x%08lX",
              (unsigned int)FM_WDG_TIMEOUT_MS, (unsigned long)wdg_cause);
    }
#endif
    return APP_OK;
}

int app_init(void)
{
    /* 0) 模式从 Flash 页头恢复：上次 COMMIT 过就直接进监测期 */
    s_mode = (uint8_t)db_mode_get();
    LOG_I("boot mode = %s", (s_mode == FM_MODE_MONITOR) ? "MONITOR" : "BUILD");

    /* 1) 同步对象 —— 先建，后面所有任务都依赖它们 */
    s_evt = os_event_create();
#if FM_ENABLE_AUDIO
    s_alarm_q = os_queue_create(sizeof(alarm_t), FM_ALARM_Q_LEN);
#endif
    s_cmd_q = os_queue_create(sizeof(cmd_t), FM_CMD_Q_LEN);
#if FM_ENABLE_AUDIO
    if (!s_evt || !s_alarm_q || !s_cmd_q) {
#else
    if (!s_evt || !s_cmd_q) {
#endif
        LOG_E("create sync objects failed");
        return APP_ERR_NOMEM;
    }

    /* 2) 各模块初始化（顺序有讲究：Flash → 白名单 → 日志 → 时间 → 硬件） */
    (void)mid_time_init();
    (void)tea5767_init();
    (void)mid_scan_init();
    (void)alarm_init();
    (void)mid_judge_init();
    (void)log_ring_init();
    (void)oled_init();
    (void)key_init();
#if FM_ENABLE_AUDIO
    (void)audio_init();
#endif
    (void)net_init();
    net_set_cmd_cb(on_net_cmd);

    /* 配网参数优先用 Flash 里存过的，没有才用默认值 */
    {
        db_net_cfg_t nc;
        if (db_net_load(&nc) == APP_OK) {
            (void)esp_config(nc.ssid, nc.pass, nc.ip, nc.port);
            LOG_I("net cfg from flash: ssid=%s -> %s:%u", nc.ssid, nc.ip, nc.port);
        } else {
            LOG_I("net cfg = built-in default (%s -> %s:%u)",
                  FM_NET_SSID, FM_NET_SERVER_IP, FM_NET_SERVER_PORT);
        }
    }

    /* 3) 建任务（栈与优先级全部来自 app_config.h） */
    if (os_task_create(&s_t_scan, "SCAN", task_scan, NULL,
                       FM_TASK_SCAN_STACK, FM_TASK_SCAN_PRIO) != 0 ||
        os_task_create(&s_t_judge, "JUDGE", task_judge, NULL,
                       FM_TASK_JUDGE_STACK, FM_TASK_JUDGE_PRIO) != 0 ||
        os_task_create(&s_t_net, "NET", task_net, NULL,
                       FM_TASK_NET_STACK, FM_TASK_NET_PRIO) != 0 ||
#if FM_ENABLE_AUDIO
        os_task_create(&s_t_audio, "AUDIO", task_audio, NULL,
                       FM_TASK_AUDIO_STACK, FM_TASK_AUDIO_PRIO) != 0 ||
#endif
        os_task_create(&s_t_ui, "UI", task_ui, NULL,
                       FM_TASK_UI_STACK, FM_TASK_UI_PRIO) != 0 ||
        os_task_create(&s_t_mon, "MON", task_mon, NULL,
                       FM_TASK_MON_STACK, FM_TASK_MON_PRIO) != 0) {
        LOG_E("create task failed (heap too small?)");
        return APP_ERR_NOMEM;
    }

    /* 4) 开跑：立刻扫一轮，别等 5 分钟 */
    os_event_set(s_evt, EVT_SCAN_REQ);

    LOG_I("tasks created, heap free = %lu bytes",
          (unsigned long)os_heap_free());
    return APP_OK;
}
