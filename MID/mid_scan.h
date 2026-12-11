/*
 * mid_scan.h —— 全频段扫描引擎
 * ============================================================================
 * 这里只做一件事：把 87.5~108.0MHz 切成 206 个 100kHz 的格子，逐格调谐、
 * 等 AGC 稳定、读场强，最后交出"一轮频谱快照"。
 *
 * 不做判断、不存 Flash、不发网络 —— 那些分别是 judge / station_db / net_at 的事。
 * 这是典型的生产者角色。
 * ============================================================================
 */
#ifndef MID_SCAN_H
#define MID_SCAN_H

#include <stdint.h>
#include "common.h"

int      mid_scan_init(void);

/* 阻塞式扫一整轮（内部每次调谐后 os_delay_ms，会主动让出 CPU）。
 * 返回 APP_OK 表示 206 点都读到了；返回 APP_ERR_TIMEOUT 表示中途被要求中止。 */
int      mid_scan_run(void);

/* 请求中止当前这一轮（由按键/命令触发） */
void     mid_scan_abort(void);
int      mid_scan_is_busy(void);

/* 取上一轮完整快照的副本；没有可用数据时返回 APP_ERR_EMPTY */
int      mid_scan_snapshot(spectrum_t *out);

/* 只读当前扫描进度，供 OLED 显示用（不改状态） */
uint16_t mid_scan_progress(void);
uint32_t mid_scan_last_cost_ms(void);

void     mid_scan_set_period(uint16_t sec);
uint16_t mid_scan_period(void);

/* 噪声底：把 206 个值排序取 30% 分位；写报告时要这张表 */
uint8_t  mid_scan_noise_floor(const spectrum_t *s);

/* 解析单个频点的场强（越界返回 0） */
uint8_t  mid_scan_level_at(const spectrum_t *s, uint16_t f10);

#endif /* MID_SCAN_H */
