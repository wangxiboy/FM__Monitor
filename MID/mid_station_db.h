/*
 * mid_station_db.h —— 合法台白名单（存内部 Flash，A/B 双页掉电安全）
 * ============================================================================
 * 白名单是整个判定逻辑的地基：先有"什么是正常"，才谈得上"什么算异常"。
 *
 * 掉电安全怎么做到：
 *   两页各有一份完整副本，页头里带 magic + seq + count + crc16。
 *   保存时永远"擦另一页 → 写入 → 回读校验"，成功了才让新页的 seq 更大。
 *   任何一步掉电，另一页都是完整可用的，db_init() 永远能取到上一版。
 * ============================================================================
 */
#ifndef MID_STATION_DB_H
#define MID_STATION_DB_H

#include <stdint.h>
#include "common.h"

int               db_init(void);

/* 保存（会擦另一页，约 40ms 阻塞；调用前后记得喂狗） */
int               db_save(void);

/* 查询/遍历 */
const wl_entry_t *wl_find(uint16_t f10);
uint16_t          wl_count(void);
const wl_entry_t *wl_at(uint16_t idx);

/* 增删改（改完需要调 db_save 才落盘） */
int  wl_add(uint16_t f10, uint8_t rssi_min, uint8_t rssi_max,
            uint8_t stereo, uint8_t t_start, uint8_t t_end, const char *name);
int  wl_del(uint16_t f10);
int  wl_set_range(uint16_t f10, uint8_t rssi_min, uint8_t rssi_max);
void wl_clear(void);

/* 装载出厂的默认表（第一次上电、Flash 空白时用） */
int  wl_load_default(void);

/* ---- 网络配置（SSID/密码/服务器）也与白名单同页保存 ----
 * 白名单最多 20 条 × 16B = 320B；网络配置块固定在页内 656 偏移处
 * （按旧版 40 条的布局算，调小 FM_WL_MAX 不会让已存配置失效）。
 * 好处：配网参数自动获得 A/B 双页 + CRC 的掉电保护，不用另开一页 Flash。 */
#define DB_NET_SSID_LEN  24
#define DB_NET_PASS_LEN  24
#define DB_NET_IP_LEN    16

typedef struct {
    char     ssid[DB_NET_SSID_LEN];
    char     pass[DB_NET_PASS_LEN];
    char     ip[DB_NET_IP_LEN];
    uint16_t port;
} db_net_cfg_t;

int  db_net_load(db_net_cfg_t *cfg);        /* APP_OK = Flash 里有有效配置 */
int  db_net_save(const db_net_cfg_t *cfg);  /* 记住并随白名单一起重存     */

/* 工作模式存在页头里，掉电后仍然记得自己是在建库还是在监测 */
uint8_t db_mode_get(void);              /* FM_MODE_BUILD / FM_MODE_MONITOR */
int     db_mode_set(uint8_t mode);

/* 自检：报告哪一页有效、条目数、CRC 是否正确 —— 写报告时直接抄这张表 */
typedef struct {
    uint32_t page_a_seq, page_b_seq;
    uint16_t page_a_cnt, page_b_cnt;
    uint8_t  page_a_ok,  page_b_ok;
    uint8_t  active_pages;      /* 1=A 2=B 0=都没用（已装默认表） */
} db_selftest_t;

void db_selftest(db_selftest_t *out);

#endif /* MID_STATION_DB_H */
