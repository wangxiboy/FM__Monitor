/*
 * app_console.c —— 串口命令行（调试期最省时间的工具）
 * ============================================================================
 * 用法：115200 8N1，直接敲命令回车。不认大小写。
 *
 *   HELP                      打印命令表
 *   STATUS                    打印运行状态（时间/网络/白名单/日志/内存）
 *   SCAN                      立即扫描一轮
 *   DUMP                      把最近一轮频谱打成 CSV（可直接贴进 Excel）
 *   THR <1-15>                改判定门限
 *   PERIOD <10-3600>          改扫描周期（秒）
 *   WL                        列出白名单
 *   WL ADD <f> [lo] [hi]      新增/修改；f 单位 0.1MHz，如 981=98.1MHz
 *   WL DEL <f>                删除
 *   WSAVE                     把白名单写入 Flash（A/B 双页）
 *   WLOAD                     丢弃内存改动，从 Flash 重新加载
 *   LOG [n]                   打印最近 n 条告警记录（默认 10）
 *   LOGCLR                    清空本地日志
 *   DBG                       打印白名单双页自检结果
 *   NET <ssid> <pass> <ip> <port>   现场改网
 *   NETSTAT                   网络统计
 *   RESET                     软复位
 *
 * 十行解析换来的是"不用重新烧录就能调参"，联调期能省几十次编译。
 * ============================================================================
 */
#define LOG_TAG "CON"

#include <string.h>

#include "app.h"
#include "app_config.h"
#include "common.h"
#include "hw_port.h"
#include "os_port.h"
#include "fmt.h"
#include "log.h"

#include "bsp_esp8266.h"
#include "mid_station_db.h"
#include "mid_log_ring.h"
#include "mid_scan.h"
#include "mid_alarm.h"
#include "mid_judge.h"
#include "mid_time.h"
#include "mid_net_at.h"
#include "mid_wl_build.h"

#if FM_ENABLE_CONSOLE

static char     s_line[FM_CONSOLE_LINE_MAX];
static uint16_t s_len;

/* 取下一个空格分隔的 token；返回 0 表示没有了 */
static int next_token(const char **pp, char *out, uint32_t cap)
{
    const char *p = *pp;
    uint32_t n = 0u;

    while (*p == ' ') {
        p++;
    }
    if (*p == '\0') {
        return 0;
    }
    while (*p && *p != ' ' && n < (cap - 1u)) {
        char c = *p++;
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        out[n++] = c;
    }
    out[n] = '\0';
    *pp = p;
    return 1;
}

static int tok_num(const char **pp, int32_t *out)
{
    char     buf[12];
    int32_t  v = 0;
    uint8_t  i = 0u;
    const char *p = *pp;

    while (*p == ' ') {
        p++;
    }
    while (*p >= '0' && *p <= '9' && i < 10u) {
        buf[i++] = *p++;
    }
    buf[i] = '\0';
    if (i == 0u) {
        return 0;
    }
    for (i = 0; buf[i]; i++) {
        v = v * 10 + (buf[i] - '0');
    }
    *out = v;
    *pp = p;
    return 1;
}

/* 原样取一个 token（保留大小写，用于 SSID/密码） */
static int next_raw(const char **pp, char *out, uint32_t cap)
{
    const char *p = *pp;
    uint32_t n = 0u;

    while (*p == ' ') {
        p++;
    }
    if (*p == '\0') {
        return 0;
    }
    while (*p && *p != ' ' && n < (cap - 1u)) {
        out[n++] = *p++;
    }
    out[n] = '\0';
    *pp = p;
    return 1;
}

static void emit_log(const char *line)
{
    LOG_I("%s", line);
}

static void cmd_status(void)
{
    char tbuf[24];
    net_stat_t ns;
    log_ring_stat_t ls;
    esp_stat_t es;

    mid_time_str(tbuf, sizeof(tbuf));
    LOG_I("---- status ----");
    LOG_I("time   : %s (%s)", tbuf,
          mid_time_is_synced() ? "synced" : "free-running");
    LOG_I("uptime : %lu s, heap free %lu B", (unsigned long)os_uptime_s(),
          (unsigned long)os_heap_free());
    LOG_I("scan   : period %u s, last %lu ms, progress %u.%u MHz",
          mid_scan_period(), (unsigned long)mid_scan_last_cost_ms(),
          FM_FREQ_TO_MHZ(mid_scan_progress()), FM_FREQ_FRAC(mid_scan_progress()));
    LOG_I("judge  : threshold %u, hits %u", mid_judge_threshold(),
          alarm_hit_needed());
    {
        spectrum_t *sp = app_peek_spectrum();
        LOG_I("mode   : %s, noise floor %d, wl %u entries",
              (app_mode() == FM_MODE_BUILD) ? "BUILD" : "MONITOR",
              (sp != NULL) ? (int)sp->noise_floor : -1, wl_count());
    }
    log_ring_stat(&ls);
    LOG_I("log    : %u/%u records, %u pages, %lu erases",
          log_ring_count(), log_ring_capacity(), ls.pages_used,
          (unsigned long)ls.erases);
    net_stat(&ns);
    esp_stat(&es);
    LOG_I("net    : %s  tx=%lu rx=%lu err=%lu reconn=%lu",
          net_state_str(), (unsigned long)es.tx_frames,
          (unsigned long)es.rx_frames, (unsigned long)es.errors,
          (unsigned long)es.reconnects);
    LOG_I("report : ok=%lu fail=%lu cached=%lu dropped=%lu",
          (unsigned long)ns.sent_ok, (unsigned long)ns.sent_fail,
          (unsigned long)ns.cached, (unsigned long)ns.dropped);
    LOG_I("----------------");
}

static void cmd_dump(void)
{
    spectrum_t *s = app_peek_spectrum();
    uint16_t f;

    if (s == NULL) {
        LOG_W("no spectrum yet");
        return;
    }
    LOG_I("ts=%lu floor=%u valid=%u", (unsigned long)s->ts, s->noise_floor,
          s->valid);
    LOG_I("freq_mhz,level");
    for (f = FM_FREQ_MIN; f <= FM_FREQ_MAX; f++) {
        log_printf('I', "CSV", "%u.%u,%u", FM_FREQ_TO_MHZ(f),
                   FM_FREQ_FRAC(f), s->rssi[f - FM_FREQ_MIN]);
    }
    LOG_I("end");
}

static void cmd_wl_list(void)
{
    uint16_t i;
    LOG_I("idx freq  lo hi st  window  name");
    for (i = 0; i < wl_count(); i++) {
        const wl_entry_t *w = wl_at(i);
        if (w) {
            LOG_I("%2u  %u.%u  %2u %2u  %u  %02u-%02u  %s", i,
                  FM_FREQ_TO_MHZ(w->freq), FM_FREQ_FRAC(w->freq),
                  w->rssi_min, w->rssi_max, w->stereo,
                  w->t_start, w->t_end, w->name);
        }
    }
}

static void cmd_log(int32_t n)
{
    uint16_t total = log_ring_count();
    uint16_t start;
    uint16_t i;
    alarm_t  a;

    if (n <= 0) {
        n = 10;
    }
    if ((uint16_t)n > total) {
        n = total;
    }
    start = (uint16_t)(total - (uint16_t)n);
    LOG_I("log: %u records, showing last %ld", total, (long)n);
    for (i = start; i < total; i++) {
        if (log_ring_get(i, &a) == APP_OK) {
            LOG_I("[%u] ts=%lu %u.%u MHz lv=%u score=%u rsn=0x%02X st=%u seq=%u",
                  i, (unsigned long)a.ts, FM_FREQ_TO_MHZ(a.freq),
                  FM_FREQ_FRAC(a.freq), a.rssi, a.score, a.reason, a.state,
                  a.seq);
        }
    }
}

static void exec(char *line)
{
    const char *p = line;
    char verb[12];
    cmd_t c;

    if (!next_token(&p, verb, sizeof(verb))) {
        return;
    }
    memset(&c, 0, sizeof(c));

    if (strcmp(verb, "HELP") == 0) {
        LOG_I("cmds: HELP STATUS SCAN DUMP THR HITS PERIOD TUNE ALM MODE BUILD MONITOR "
              "CAND COMMIT WL WSAVE WLOAD WLCLEAR LOG LOGCLR DBG NET NETSTAT RESET");
    } else if (strcmp(verb, "STATUS") == 0) {
        cmd_status();
    } else if (strcmp(verb, "MODE") == 0) {
        LOG_I("mode = %s, whitelist %u entries",
              (app_mode() == FM_MODE_BUILD) ? "BUILD" : "MONITOR", wl_count());
    } else if (strcmp(verb, "BUILD") == 0) {
        cmd_t c;
        c.cmd = CMD_BUILD_MODE;
        c.arg8 = 0u;
        c.arg16 = 0u;
        c.ts = mid_time_now();
        (void)app_post_cmd(&c);
        LOG_I("-> BUILD mode requested (alarms off, statistics reset)");
    } else if (strcmp(verb, "MONITOR") == 0) {
        cmd_t c;
        c.cmd = CMD_MONITOR_MODE;
        c.arg8 = 0u;
        c.arg16 = 0u;
        c.ts = mid_time_now();
        (void)app_post_cmd(&c);
        LOG_I("-> MONITOR mode requested (uses current whitelist)");
    } else if (strcmp(verb, "CAND") == 0) {
        int32_t pct = 0;
        if (tok_num(&p, &pct) && pct > 0) {
            wlb_set_pct((uint8_t)CLAMP(pct, 10, 100));
        }
        app_report_candidates(emit_log);
    } else if (strcmp(verb, "COMMIT") == 0) {
        cmd_t c;
        int32_t pct = 0;
        if (tok_num(&p, &pct) && pct > 0) {
            wlb_set_pct((uint8_t)CLAMP(pct, 10, 100));
        }
        c.cmd = CMD_COMMIT_WL;
        c.arg8 = wlb_get_pct();
        c.arg16 = 0u;
        c.ts = mid_time_now();
        (void)app_post_cmd(&c);
        LOG_I("-> COMMIT requested (min_hits=%u%%)", c.arg8);
    } else if (strcmp(verb, "WLCLEAR") == 0) {
        cmd_t c;
        c.cmd = CMD_WL_CLEAR;
        c.arg8 = 0u;
        c.arg16 = 0u;
        c.ts = mid_time_now();
        (void)app_post_cmd(&c);
        LOG_I("-> WLCLEAR requested");
    } else if (strcmp(verb, "SCAN") == 0) {
        c.cmd = CMD_SCAN_NOW;
        (void)app_post_cmd(&c);
        LOG_I("scan requested");
    } else if (strcmp(verb, "DUMP") == 0) {
        cmd_dump();
    } else if (strcmp(verb, "THR") == 0) {
        int32_t v;
        if (tok_num(&p, &v)) {
            c.cmd = CMD_SET_THR;
            c.arg8 = (uint8_t)CLAMP(v, 1, 15);
            (void)app_post_cmd(&c);
            LOG_I("threshold -> %u", c.arg8);
        } else {
            LOG_W("usage: THR <1-15>");
        }
    } else if (strcmp(verb, "HITS") == 0) {
        int32_t v;
        if (tok_num(&p, &v)) {
            c.cmd = CMD_SET_HITS;
            c.arg8 = (uint8_t)CLAMP(v, 1, 9);
            (void)app_post_cmd(&c);
            LOG_I("hits needed -> %u", c.arg8);
        } else {
            LOG_W("usage: HITS <1-9>  (default 3; HITS 1 = alarm on first hit)");
        }
    } else if (strcmp(verb, "PERIOD") == 0) {
        int32_t v;
        if (tok_num(&p, &v)) {
            c.cmd = CMD_SET_PERIOD;
            c.arg16 = (uint16_t)CLAMP(v, 10, 3600);
            (void)app_post_cmd(&c);
            LOG_I("period -> %u s", c.arg16);
        } else {
            LOG_W("usage: PERIOD <10-3600>");
        }
    } else if (strcmp(verb, "TUNE") == 0) {
        int32_t v;
        if (tok_num(&p, &v)) {
            if (v == 0) {
                app_request_scan();     /* 恢复自动扫描（顺带退出听台） */
                LOG_I("TUNE 0 -> back to auto scan");
            } else if (app_listen_start((uint16_t)v) != APP_OK) {
                LOG_W("TUNE failed (freq %ld, e.g. TUNE 934)", (long)v);
            }
        } else {
            LOG_W("usage: TUNE <freq*10>  e.g. TUNE 934 ; TUNE 0 = exit");
        }
    } else if (strcmp(verb, "ALM") == 0) {
        int32_t v;
        if (tok_num(&p, &v)) {
            static const char *nm[4] = {"IDLE", "SUSPECT", "ALARM", "CLOSED"};
            uint8_t st = alarm_state_at((uint16_t)v);
            LOG_I("alarm %u.%u MHz: state=%u(%s) hit=%u",
                  FM_FREQ_TO_MHZ((uint16_t)v), FM_FREQ_FRAC((uint16_t)v),
                  (unsigned)st, (st < 4u) ? nm[st] : "?",
                  alarm_hit_count((uint16_t)v));
        } else {
            LOG_W("usage: ALM <freq*10>  e.g. ALM 934");
        }
    } else if (strcmp(verb, "WL") == 0) {
        char sub[8];
        if (!next_token(&p, sub, sizeof(sub))) {
            cmd_wl_list();
            return;
        }
        if (strcmp(sub, "ADD") == 0) {
            int32_t f, lo = 4, hi = 15;
            if (!tok_num(&p, &f)) {
                LOG_W("usage: WL ADD <f> [lo] [hi]");
                return;
            }
            (void)tok_num(&p, &lo);
            (void)tok_num(&p, &hi);
            if (wl_add((uint16_t)f, (uint8_t)CLAMP(lo, 0, 15),
                       (uint8_t)CLAMP(hi, 0, 15), 1u, 6u, 24u, NULL) == APP_OK) {
                LOG_I("added %ld (wl=%u), remember: WSAVE", (long)f, wl_count());
            } else {
                LOG_W("add failed");
            }
        } else if (strcmp(sub, "DEL") == 0) {
            int32_t f;
            if (tok_num(&p, &f) &&
                wl_del((uint16_t)f) == APP_OK) {
                LOG_I("deleted %ld (wl=%u), remember: WSAVE", (long)f, wl_count());
            } else {
                LOG_W("del failed");
            }
        } else {
            cmd_wl_list();
        }
    } else if (strcmp(verb, "WSAVE") == 0) {
        LOG_I("saving whitelist ...");
        LOG_I("save %s", (db_save() == APP_OK) ? "OK" : "FAILED");
    } else if (strcmp(verb, "WLOAD") == 0) {
        (void)db_init();
        LOG_I("reloaded, wl=%u", wl_count());
    } else if (strcmp(verb, "LOG") == 0) {
        int32_t n = 10;
        (void)tok_num(&p, &n);
        cmd_log(n);
    } else if (strcmp(verb, "LOGCLR") == 0) {
        (void)log_ring_clear();
    } else if (strcmp(verb, "DBG") == 0) {
        db_selftest_t d;
        db_selftest(&d);
        LOG_I("pageA ok=%u seq=%lu cnt=%u", d.page_a_ok,
              (unsigned long)d.page_a_seq, d.page_a_cnt);
        LOG_I("pageB ok=%u seq=%lu cnt=%u", d.page_b_ok,
              (unsigned long)d.page_b_seq, d.page_b_cnt);
        LOG_I("active page=%u", d.active_pages);
    } else if (strcmp(verb, "NET") == 0) {
        char ssid[24], pass[24], ip[20];
        int32_t port;
        if (next_raw(&p, ssid, sizeof(ssid)) &&
            next_raw(&p, pass, sizeof(pass)) &&
            next_raw(&p, ip, sizeof(ip)) &&
            tok_num(&p, &port)) {
            db_net_cfg_t nc;
            memset(&nc, 0, sizeof(nc));
            (void)fmt_strcpy(nc.ssid, sizeof(nc.ssid), ssid);
            (void)fmt_strcpy(nc.pass, sizeof(nc.pass), pass);
            (void)fmt_strcpy(nc.ip, sizeof(nc.ip), ip);
            nc.port = (uint16_t)port;

            (void)esp_config(nc.ssid, nc.pass, nc.ip, nc.port);
            LOG_I("net -> %s / %s:%ld", nc.ssid, nc.ip, (long)port);
            if (db_net_save(&nc) == APP_OK) {
                LOG_I("net config saved to flash (survives reboot)");
            } else {
                LOG_E("net config save FAILED (falls back after reboot)");
            }
        } else {
            LOG_W("usage: NET <ssid> <pass> <ip> <port>");
        }
    } else if (strcmp(verb, "NETSTAT") == 0) {
        net_stat_t ns;
        net_stat(&ns);
        LOG_I("state=%s ok=%lu fail=%lu cached=%lu dropped=%lu",
              net_state_str(), (unsigned long)ns.sent_ok,
              (unsigned long)ns.sent_fail, (unsigned long)ns.cached,
              (unsigned long)ns.dropped);
    } else if (strcmp(verb, "RESET") == 0) {
        LOG_W("rebooting ...");
        os_delay_ms(50);
        os_reboot();
    } else {
        LOG_W("unknown: %s (try HELP)", verb);
    }
}

void app_console_poll(void)
{
    uint8_t c;

    while (hw_uart_read(HW_UART_DEBUG, &c, 1u) == 1u) {
        if (c == '\r' || c == '\n') {
            if (s_len) {
                s_line[s_len] = '\0';
                exec(s_line);
                s_len = 0u;
            }
        } else if (c == 0x08u || c == 0x7Fu) {      /* 退格 */
            if (s_len) {
                s_len--;
            }
        } else if (s_len < (FM_CONSOLE_LINE_MAX - 1u)) {
            s_line[s_len++] = (char)c;
        }
    }
}

#else

void app_console_poll(void) { }

#endif /* FM_ENABLE_CONSOLE */
