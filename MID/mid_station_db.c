/*
 * mid_station_db.c —— 白名单持久化（A/B 双页 + 模式位 + 网络配置同页）
 * ============================================================================
 * 页布局（每页 1KB）：
 *   [0..15]   页头 {magic 'WL02', seq, count, crc16, flags, rsvd}
 *   [16..335] 条目数组，最多 20 条 × 16B = 320B
 *   [656..731] 网络配置块（76B）：SSID/密码/服务器 IP/端口
 *   [732..1023] 余量
 *
 * 掉电安全：两页各存一份完整副本，页头带 seq + crc。
 * 保存时永远"写另一页 → 回读校验 → 成功了才算数"，
 * 任何一步断电，另一页仍然完整，db_init() 总能取到上一版。
 *
 * flags.bit0 = 已建库（1 = 监测模式，0 = 建库模式）。
 * 它跟白名单在同一个页头里，所以"白名单生效"和"切到监测模式"是原子的：
 * 不会出现"名单写进去了但模式没切过来"的中间态。
 * ============================================================================
 */
#define LOG_TAG "DB"

#include <string.h>

#include "mid_station_db.h"
#include "bsp_flash.h"
#include "os_port.h"
#include "log.h"

#define WL_MAGIC        0x574C3032u         /* 'WL02'：页头加了 flags 字段 */
#define WL_PAGE_SIZE    FM_FLASH_PAGE_SIZE
#define WL_HDR_SIZE     16u
#define WL_MAX_PER_PAGE ((WL_PAGE_SIZE - WL_HDR_SIZE) / sizeof(wl_entry_t))

#define WL_FLAG_COMMITTED  0x0001u          /* bit0 = 已建库 */

/* 网络配置块：紧跟在条目区之后的空闲区 */
#define NET_MAGIC       0x4E433031u         /* 'NC01' */
/* 网络配置块偏移固定为 16 + 40*16 = 656（旧固件的条目区按 40 条算）。
 * 这样把 FM_WL_MAX 调小（20）后，Flash 里已存的网络配置仍在原地址，
 * 刷固件不会把 Wi-Fi 配置弄丢。 */
#define NET_BLOCK_OFF   (WL_HDR_SIZE + 40u * sizeof(wl_entry_t))

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint16_t count;
    uint16_t crc;           /* 对条目区算 CRC16 */
    uint16_t flags;
    uint16_t rsvd;
} wl_hdr_t;

typedef struct {
    uint32_t magic;
    uint16_t crc;           /* 覆盖整个结构（crc 字段按 0 参与计算） */
    uint8_t  valid;
    uint8_t  rsvd0;
    char     ssid[DB_NET_SSID_LEN];
    char     pass[DB_NET_PASS_LEN];
    char     ip[DB_NET_IP_LEN];
    uint16_t port;
    uint16_t rsvd1;
} net_block_t;

/* 内存里的当前表 */
static wl_entry_t  s_wl[FM_WL_MAX];
static uint16_t    s_cnt;
static uint32_t    s_seq;
static uint16_t    s_flags;
static uint8_t     s_active;     /* 1=A 页, 2=B 页, 0=还没落过盘 */
static uint8_t     s_inited;
static net_block_t s_net;
static uint8_t     s_net_valid;

static db_selftest_t s_dbg;

static int net_block_load(uint8_t page);

/* ------------------------------------------------------------ 内部辅助 */
static uint32_t page_addr(uint8_t page)
{
    return (page == 1u) ? FM_WL_PAGE_A : FM_WL_PAGE_B;
}

static int page_load(uint8_t page, wl_hdr_t *hdr, wl_entry_t *dst, uint16_t max)
{
    wl_hdr_t h;
    uint16_t i;

    if (bsp_flash_read(page_addr(page), &h, sizeof(h)) != APP_OK) {
        return APP_ERR_IO;
    }
    if (h.magic != WL_MAGIC || h.count > max || h.count > WL_MAX_PER_PAGE) {
        return APP_ERR_CRC;
    }
    if (bsp_flash_read(page_addr(page) + WL_HDR_SIZE, dst,
                       (uint32_t)h.count * sizeof(wl_entry_t)) != APP_OK) {
        return APP_ERR_IO;
    }
    if (bsp_crc16(dst, (uint32_t)h.count * sizeof(wl_entry_t)) != h.crc) {
        return APP_ERR_CRC;
    }
    for (i = 0; i < h.count; i++) {
        if (dst[i].freq < FM_FREQ_MIN || dst[i].freq > FM_FREQ_MAX) {
            return APP_ERR_CRC;
        }
    }
    if (hdr) {
        *hdr = h;
    }
    return APP_OK;
}

/* ---------------------------------------------------- 网络配置块读写 */
static uint16_t net_block_crc(const net_block_t *b)
{
    net_block_t tmp = *b;
    tmp.crc = 0u;
    return bsp_crc16(&tmp, (uint32_t)sizeof(tmp));
}

static int net_block_load(uint8_t page)
{
    net_block_t b;

    memset(&s_net, 0, sizeof(s_net));
    s_net_valid = 0u;

    if (bsp_flash_read(page_addr(page) + NET_BLOCK_OFF, &b, sizeof(b)) != APP_OK) {
        return APP_ERR_IO;
    }
    if (b.magic != NET_MAGIC || b.valid != 1u) {
        return APP_ERR_EMPTY;
    }
    if (net_block_crc(&b) != b.crc) {
        LOG_W("net config crc mismatch, ignore");
        return APP_ERR_CRC;
    }
    b.ssid[DB_NET_SSID_LEN - 1u] = '\0';
    b.pass[DB_NET_PASS_LEN - 1u] = '\0';
    b.ip[DB_NET_IP_LEN - 1u]     = '\0';
    s_net = b;
    s_net_valid = 1u;
    LOG_I("net config loaded: ssid=%s ip=%s port=%u", s_net.ssid, s_net.ip,
          s_net.port);
    return APP_OK;
}

static int net_block_write(uint32_t addr)
{
    if (!s_net_valid) {
        return APP_OK;              /* 没配过网就保持空白 */
    }
    s_net.magic = NET_MAGIC;
    s_net.valid = 1u;
    s_net.crc   = net_block_crc(&s_net);
    return bsp_flash_write(addr + NET_BLOCK_OFF, &s_net, sizeof(s_net));
}

/* ------------------------------------------------ 网络配置对外接口 */
int db_net_load(db_net_cfg_t *cfg)
{
    if (cfg == NULL) {
        return APP_ERR_PARAM;
    }
    if (!s_net_valid) {
        return APP_ERR_EMPTY;
    }
    memset(cfg, 0, sizeof(*cfg));
    memcpy(cfg->ssid, s_net.ssid, DB_NET_SSID_LEN);
    memcpy(cfg->pass, s_net.pass, DB_NET_PASS_LEN);
    memcpy(cfg->ip,   s_net.ip,   DB_NET_IP_LEN);
    cfg->port = s_net.port;
    return APP_OK;
}

int db_net_save(const db_net_cfg_t *cfg)
{
    if (cfg == NULL) {
        return APP_ERR_PARAM;
    }
    memset(&s_net, 0, sizeof(s_net));
    memcpy(s_net.ssid, cfg->ssid, DB_NET_SSID_LEN - 1u);
    memcpy(s_net.pass, cfg->pass, DB_NET_PASS_LEN - 1u);
    memcpy(s_net.ip,   cfg->ip,   DB_NET_IP_LEN - 1u);
    s_net.port = cfg->port;
    s_net_valid = 1u;
    return db_save();               /* 与白名单一起写进同一页 */
}

/* ------------------------------------------------------------ 初始化 */
int db_init(void)
{
    wl_hdr_t ha, hb;
    int      ra, rb;

    memset(s_wl, 0, sizeof(s_wl));
    memset(&s_dbg, 0, sizeof(s_dbg));
    s_cnt = 0u;
    s_seq = 0u;
    s_flags = 0u;
    s_active = 0u;

    ra = page_load(1u, &ha, s_wl, FM_WL_MAX);
    rb = page_load(2u, &hb, s_wl, FM_WL_MAX);   /* 临时用，下面会重读 */

    s_dbg.page_a_ok  = (ra == APP_OK) ? 1u : 0u;
    s_dbg.page_b_ok  = (rb == APP_OK) ? 1u : 0u;
    s_dbg.page_a_seq = (ra == APP_OK) ? ha.seq : 0u;
    s_dbg.page_b_seq = (rb == APP_OK) ? hb.seq : 0u;
    s_dbg.page_a_cnt = (ra == APP_OK) ? ha.count : 0u;
    s_dbg.page_b_cnt = (rb == APP_OK) ? hb.count : 0u;

    if (ra == APP_OK && (rb != APP_OK || ha.seq >= hb.seq)) {
        (void)page_load(1u, &ha, s_wl, FM_WL_MAX);
        s_cnt   = ha.count;
        s_seq   = ha.seq;
        s_flags = ha.flags;
        s_active = 1u;
        (void)net_block_load(1u);
    } else if (rb == APP_OK) {
        (void)page_load(2u, &hb, s_wl, FM_WL_MAX);
        s_cnt   = hb.count;
        s_seq   = hb.seq;
        s_flags = hb.flags;
        s_active = 2u;
        (void)net_block_load(2u);
    } else {
        /* 两页都无效：全空表，进建库模式 */
        LOG_W("both pages invalid -> empty whitelist, BUILD mode");
    }

    s_dbg.active_pages = s_active;
    s_inited = 1u;

    LOG_I("db: %u entries, page=%c seq=%lu flags=0x%04X",
          s_cnt, s_active ? (s_active == 1u ? 'A' : 'B') : '-',
          (unsigned long)s_seq, s_flags);
    return APP_OK;
}

/* ------------------------------------------------------------ 保存 */
int db_save(void)
{
    wl_hdr_t h;
    uint8_t  dst = (s_active == 1u) ? 2u : 1u;
    uint32_t addr = page_addr(dst);
    wl_hdr_t chk;

    if (!s_inited) {
        return APP_ERR;
    }
    os_wdg_feed();

    memset(&h, 0xFF, sizeof(h));
    h.magic = WL_MAGIC;
    h.seq   = s_seq + 1u;
    h.count = s_cnt;
    h.flags = s_flags;
    h.crc   = bsp_crc16(s_wl, (uint32_t)s_cnt * sizeof(wl_entry_t));

    if (bsp_flash_erase_page(addr) != APP_OK) {
        LOG_E("erase page %u failed", dst);
        return APP_ERR_IO;
    }
    os_wdg_feed();

    if (bsp_flash_write(addr, &h, sizeof(h)) != APP_OK ||
        bsp_flash_write(addr + WL_HDR_SIZE, s_wl,
                        (uint32_t)s_cnt * sizeof(wl_entry_t)) != APP_OK ||
        net_block_write(addr) != APP_OK) {
        LOG_E("write page %u failed", dst);
        return APP_ERR_IO;
    }
    os_wdg_feed();

    /* 回读校验：不合格就放弃，当前页依然是旧的，数据不丢 */
    if (page_load(dst, &chk, s_wl, FM_WL_MAX) != APP_OK) {
        LOG_E("verify page %u failed, keep old", dst);
        return APP_ERR_CRC;
    }

    s_seq    = h.seq;
    s_active = dst;
    s_dbg.active_pages = dst;
    LOG_I("saved to page %c (seq=%lu, cnt=%u, flags=0x%04X)",
          (dst == 1u) ? 'A' : 'B', (unsigned long)s_seq, s_cnt, s_flags);
    return APP_OK;
}

/* ------------------------------------------------------------ 查询 */
const wl_entry_t *wl_find(uint16_t f10)
{
    uint16_t i;

    for (i = 0; i < s_cnt; i++) {
        if (s_wl[i].freq == f10) {
            return &s_wl[i];
        }
    }
    return NULL;
}

uint16_t wl_count(void)
{
    return s_cnt;
}

const wl_entry_t *wl_at(uint16_t idx)
{
    return (idx < s_cnt) ? &s_wl[idx] : NULL;
}

/* ------------------------------------------------------------ 增删改 */
int wl_add(uint16_t f10, uint8_t rssi_min, uint8_t rssi_max,
           uint8_t stereo, uint8_t t_start, uint8_t t_end, const char *name)
{
    wl_entry_t *e;
    uint8_t i;

    if (f10 < FM_FREQ_MIN || f10 > FM_FREQ_MAX || s_cnt >= FM_WL_MAX) {
        return APP_ERR_PARAM;
    }

    e = (wl_entry_t *)wl_find(f10);
    if (e == NULL) {
        e = &s_wl[s_cnt++];
        memset(e, 0, sizeof(*e));
    }
    e->freq     = f10;
    e->rssi_min = rssi_min;
    e->rssi_max = rssi_max;
    e->stereo   = stereo;
    e->t_start  = t_start;
    e->t_end    = t_end;
    memset(e->name, 0, sizeof(e->name));
    if (name) {
        for (i = 0; i < sizeof(e->name) - 1u && name[i]; i++) {
            e->name[i] = name[i];
        }
    }
    return APP_OK;
}

int wl_del(uint16_t f10)
{
    uint16_t i;

    for (i = 0; i < s_cnt; i++) {
        if (s_wl[i].freq == f10) {
            if (i + 1u < s_cnt) {
                memmove(&s_wl[i], &s_wl[i + 1u],
                        (uint32_t)(s_cnt - i - 1u) * sizeof(wl_entry_t));
            }
            s_cnt--;
            return APP_OK;
        }
    }
    return APP_ERR_EMPTY;
}

int wl_set_range(uint16_t f10, uint8_t rssi_min, uint8_t rssi_max)
{
    wl_entry_t *e = (wl_entry_t *)wl_find(f10);

    if (e == NULL) {
        return APP_ERR_EMPTY;
    }
    e->rssi_min = rssi_min;
    e->rssi_max = rssi_max;
    return APP_OK;
}

void wl_clear(void)
{
    memset(s_wl, 0, sizeof(s_wl));
    s_cnt = 0u;
    s_flags &= (uint16_t)~WL_FLAG_COMMITTED;
}

int wl_load_default(void)
{
    /* 出厂不预置任何台：白名单必须由现场建库产生，
     * 否则"这是合法台"就是拍脑袋定的，答辩时说不清来源。 */
    wl_clear();
    s_seq = 0u;
    s_active = 0u;
    return APP_OK;
}

/* ------------------------------------------------------------ 模式 */
uint8_t db_mode_get(void)
{
    return (s_flags & WL_FLAG_COMMITTED) ? FM_MODE_MONITOR : FM_MODE_BUILD;
}

int db_mode_set(uint8_t mode)
{
    if (mode == FM_MODE_MONITOR) {
        s_flags |= WL_FLAG_COMMITTED;
    } else {
        s_flags &= (uint16_t)~WL_FLAG_COMMITTED;
    }
    return db_save();
}

/* ------------------------------------------------------------ 自检 */
void db_selftest(db_selftest_t *out)
{
    if (out) {
        *out = s_dbg;
        out->active_pages = s_active;
    }
}
