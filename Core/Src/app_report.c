/*
 * app_report.c —— 文本报告（状态 / 候选表），串口与网络共用同一份格式
 * ============================================================================
 * 为什么单独一个文件：
 *   同一段文本要能被两条通道使用：
 *     串口  → LOG_I("%s", line)
 *     网络  → 打包成 TXT 帧发给上位机
 *   所以这里只负责"把每行文本拼出来"，然后回调 emit()，不关心往哪发。
 *
 * 只用公共接口（mid_* / bsp_* 的对外函数），不碰任何模块内部变量。
 * ============================================================================
 */
#define LOG_TAG "RPT"

#include "app.h"
#include "app_config.h"
#include "common.h"
#include "fmt.h"
#include "log.h"
#include "os_port.h"

#include "bsp_esp8266.h"
#include "mid_alarm.h"
#include "mid_judge.h"
#include "mid_log_ring.h"
#include "mid_net_at.h"
#include "mid_scan.h"
#include "mid_station_db.h"
#include "mid_time.h"
#include "mid_wl_build.h"

#define RPT_LINE_MAX   72u

static void emitf(app_emit_fn emit, const char *fmt, ...)
{
    char    line[RPT_LINE_MAX];
    va_list ap;

    va_start(ap, fmt);
    (void)fmt_vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    emit(line);
}

void app_report_status(app_emit_fn emit)
{
    char tbuf[24];
    net_stat_t      ns;
    log_ring_stat_t ls;
    esp_stat_t      es;

    if (emit == NULL) {
        return;
    }
    mid_time_str(tbuf, sizeof(tbuf));
    net_stat(&ns);
    log_ring_stat(&ls);
    esp_stat(&es);

    emitf(emit, "---- status ----");
    emitf(emit, "time   : %s (%s)", tbuf,
          mid_time_is_synced() ? "synced" : "free-running");
    emitf(emit, "uptime : %lu s, heap free %lu B",
          (unsigned long)os_uptime_s(), (unsigned long)os_heap_free());
    emitf(emit, "mode   : %s, wl %u entries",
          (app_mode() == FM_MODE_BUILD) ? "BUILD" : "MONITOR", wl_count());
    emitf(emit, "scan   : period %u s, last %lu ms, at %u.%u MHz",
          mid_scan_period(), (unsigned long)mid_scan_last_cost_ms(),
          FM_FREQ_TO_MHZ(mid_scan_progress()), FM_FREQ_FRAC(mid_scan_progress()));
    emitf(emit, "judge  : threshold %u, hits %u, build rounds %u, candidates %u",
          mid_judge_threshold(), alarm_hit_needed(), wlb_rounds(),
          wlb_cand_count());
    emitf(emit, "log    : %u/%u records, %u page(s)",
          log_ring_count(), log_ring_capacity(), ls.pages_used);
    emitf(emit, "net    : %s, tx %lu rx %lu err %lu reconn %lu",
          net_state_str(), (unsigned long)es.tx_frames,
          (unsigned long)es.rx_frames, (unsigned long)es.errors,
          (unsigned long)es.reconnects);
    emitf(emit, "report : ok %lu fail %lu cached %lu dropped %lu",
          (unsigned long)ns.sent_ok, (unsigned long)ns.sent_fail,
          (unsigned long)ns.cached, (unsigned long)ns.dropped);
    emitf(emit, "----------------");
}

void app_report_candidates(app_emit_fn emit)
{
    uint16_t  i;
    uint16_t  n;
    wl_cand_t c;

    if (emit == NULL) {
        return;
    }
    n = wlb_cand_count();
    emitf(emit, "-- candidates: %u (from %u rounds, min_hits=%u%%)",
          n, wlb_rounds(), wlb_get_pct());
    emitf(emit, "idx  freq    hits  lv[min..max]  day night");

    if (n == 0u) {
        emitf(emit, "(none) let it scan more rounds, or check antenna");
        return;
    }
    for (i = 0; i < n; i++) {
        if (wlb_cand_get(i, &c) == APP_OK) {
            emitf(emit, "%2u   %u.%u   %3u   %2u..%2u        %u   %u",
                  i, FM_FREQ_TO_MHZ(c.freq), FM_FREQ_FRAC(c.freq),
                  c.hits, c.lv_min, c.lv_max, c.seen_day, c.seen_night);
        }
    }
    emitf(emit, "-- end");
}

void app_report_whitelist(app_emit_fn emit)
{
    uint16_t i;

    if (emit == NULL) {
        return;
    }
    emitf(emit, "-- whitelist: %u entries", wl_count());
    for (i = 0; i < wl_count(); i++) {
        const wl_entry_t *w = wl_at(i);
        if (w) {
            emitf(emit, "%2u  %u.%u  lv %2u..%2u  win %02u-%02u  %s",
                  i, FM_FREQ_TO_MHZ(w->freq), FM_FREQ_FRAC(w->freq),
                  w->rssi_min, w->rssi_max, w->t_start, w->t_end, w->name);
        }
    }
}
