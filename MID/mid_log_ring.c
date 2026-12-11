/*
 * mid_log_ring.c —— 环形日志实现
 */
#define LOG_TAG "LOGR"

#include <string.h>

#include "mid_log_ring.h"
#include "bsp_flash.h"
#include "os_port.h"
#include "log.h"

#define LOG_MAGIC       0x4C473031u         /* 'LG01' */
#define LOG_HDR_SIZE    16u
#define LOG_REC_SIZE    sizeof(alarm_t)     /* 16 */
#define LOG_PER_PAGE    ((FM_FLASH_PAGE_SIZE - LOG_HDR_SIZE) / LOG_REC_SIZE)
#define LOG_PAGES       FM_LOG_PAGES

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint32_t rsvd[2];
} log_hdr_t;

typedef struct {
    uint8_t  valid;         /* 页头有效 */
    uint32_t seq;
    uint16_t count;         /* 该页已有记录数 */
} page_info_t;

static page_info_t s_page[LOG_PAGES];
static uint8_t     s_cur;       /* 当前写入页 */
static uint16_t    s_cur_idx;   /* 当前页写到哪里 */
static uint16_t    s_total;
static uint32_t    s_erases;
static uint8_t     s_inited;

static uint32_t page_base(uint8_t p)
{
    return FM_LOG_PAGE_BASE + (uint32_t)p * FM_FLASH_PAGE_SIZE;
}

/* 记录是否"看起来是空的"：全 0xFF */
static int rec_is_blank(const alarm_t *a)
{
    const uint8_t *p = (const uint8_t *)a;
    uint32_t i;
    for (i = 0; i < sizeof(alarm_t); i++) {
        if (p[i] != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

/* 记录是否有效（写了一半的记录也要能识别出来） */
static int rec_is_valid(const alarm_t *a)
{
    if (rec_is_blank(a)) {
        return 0;
    }
    if (a->freq < FM_FREQ_MIN || a->freq > FM_FREQ_MAX) {
        return 0;
    }
    if (a->state > ALARM_ST_CLOSED) {
        return 0;
    }
    return 1;
}

static int page_scan(uint8_t p, page_info_t *info)
{
    log_hdr_t h;
    uint16_t  i;
    alarm_t   rec;

    memset(info, 0, sizeof(*info));

    if (bsp_flash_read(page_base(p), &h, sizeof(h)) != APP_OK) {
        return APP_ERR_IO;
    }
    if (h.magic != LOG_MAGIC) {
        return APP_ERR_EMPTY;
    }
    info->valid = 1u;
    info->seq   = h.seq;

    for (i = 0; i < LOG_PER_PAGE; i++) {
        if (bsp_flash_read(page_base(p) + LOG_HDR_SIZE + i * LOG_REC_SIZE,
                           &rec, sizeof(rec)) != APP_OK) {
            break;
        }
        if (!rec_is_valid(&rec)) {
            break;
        }
    }
    info->count = i;
    return APP_OK;
}

int log_ring_init(void)
{
    uint8_t p;
    uint8_t best = 0xFFu;
    uint32_t best_seq = 0u;

    memset(s_page, 0, sizeof(s_page));
    s_total = 0u;
    s_cur = 0u;
    s_cur_idx = 0u;
    s_erases = 0u;
    s_inited = 1u;

    for (p = 0; p < LOG_PAGES; p++) {
        if (page_scan(p, &s_page[p]) == APP_OK) {
            s_total += s_page[p].count;
            if (best == 0xFFu || s_page[p].seq > best_seq) {
                best_seq = s_page[p].seq;
                best = p;
            }
        } else {
            s_page[p].valid = 0u;
            s_page[p].count = 0u;
            s_page[p].seq = 0u;
        }
    }

    if (best == 0xFFu) {
        s_cur = 0u;
        s_cur_idx = 0u;
        LOG_I("no page with magic, will format page 0 on first append");
    } else {
        s_cur = best;
        s_cur_idx = s_page[best].count;
        if (s_cur_idx >= LOG_PER_PAGE) {
            s_cur = (uint8_t)((best + 1u) % LOG_PAGES);
            s_cur_idx = 0u;
            s_page[s_cur].valid = 0u;
        }
    }
    LOG_I("init: %u records in %u page(s), cur=%u/%u", s_total, LOG_PAGES,
          s_cur, s_cur_idx);
    return APP_OK;
}

static int page_format(uint8_t p)
{
    log_hdr_t h;

    /* 擦除 20~40ms，前后各喂一次狗 */
    os_wdg_feed();
    if (bsp_flash_erase_page(page_base(p)) != APP_OK) {
        return APP_ERR_IO;
    }
    os_wdg_feed();

    h.magic = LOG_MAGIC;
    h.seq   = ((s_page[p].seq > 0u) ? s_page[p].seq : 0u) + 1u;
    h.rsvd[0] = 0u;
    h.rsvd[1] = 0u;
    if (bsp_flash_write(page_base(p), &h, sizeof(h)) != APP_OK) {
        return APP_ERR_IO;
    }
    s_page[p].valid = 1u;
    s_page[p].seq = h.seq;
    s_page[p].count = 0u;
    s_erases++;
    return APP_OK;
}

int log_ring_append(const alarm_t *a)
{
    alarm_t rec;
    uint32_t addr;

    if (a == NULL) {
        return APP_ERR_PARAM;
    }
    if (!s_inited) {
        (void)log_ring_init();
    }

    /* 当前页还没格式化过（第一次上电 / 刚翻页）就格式化它 */
    if (!s_page[s_cur].valid) {
        if (page_format(s_cur) != APP_OK) {
            LOG_E("format page %u failed", s_cur);
            return APP_ERR_IO;
        }
        s_cur_idx = 0u;
    }

    if (s_cur_idx >= LOG_PER_PAGE) {
        uint8_t next = (uint8_t)((s_cur + 1u) % LOG_PAGES);
        /* 翻页：擦掉下一页（如果它有数据，说明绕了一圈，最旧的被覆盖） */
        s_cur = next;
        s_cur_idx = 0u;
        s_total = (s_total >= s_page[next].count) ?
                  (uint16_t)(s_total - s_page[next].count) : 0u;
        if (page_format(s_cur) != APP_OK) {
            return APP_ERR_IO;
        }
    }

    rec = *a;
    addr = page_base(s_cur) + LOG_HDR_SIZE + (uint32_t)s_cur_idx * LOG_REC_SIZE;
    if (bsp_flash_write(addr, &rec, sizeof(rec)) != APP_OK) {
        LOG_E("append at 0x%08lx failed", (unsigned long)addr);
        return APP_ERR_IO;
    }
    s_cur_idx++;
    s_page[s_cur].count = s_cur_idx;
    s_total++;
    return APP_OK;
}

uint16_t log_ring_count(void)
{
    return s_total;
}

uint16_t log_ring_capacity(void)
{
    return (uint16_t)(LOG_PAGES * LOG_PER_PAGE);
}

int log_ring_get(uint16_t idx, alarm_t *out)
{
    uint8_t  p;
    uint16_t skip = idx;
    uint8_t  order[LOG_PAGES];
    uint8_t  i, j, n = 0u;

    if (out == NULL || idx >= s_total) {
        return APP_ERR_PARAM;
    }

    /* 按 seq 升序得到"从旧到新"的页序 */
    for (i = 0; i < LOG_PAGES; i++) {
        if (s_page[i].valid && s_page[i].count > 0u) {
            order[n++] = i;
        }
    }
    for (i = 1; i < n; i++) {
        j = i;
        while (j > 0u && s_page[order[j - 1u]].seq > s_page[order[j]].seq) {
            uint8_t t = order[j];
            order[j] = order[j - 1u];
            order[j - 1u] = t;
            j--;
        }
    }

    for (i = 0; i < n; i++) {
        p = order[i];
        if (skip < s_page[p].count) {
            return bsp_flash_read(page_base(p) + LOG_HDR_SIZE +
                                  (uint32_t)skip * LOG_REC_SIZE,
                                  out, sizeof(*out));
        }
        skip = (uint16_t)(skip - s_page[p].count);
    }
    return APP_ERR_EMPTY;
}

int log_ring_clear(void)
{
    uint8_t p;
    for (p = 0; p < LOG_PAGES; p++) {
        os_wdg_feed();
        if (bsp_flash_erase_page(page_base(p)) != APP_OK) {
            return APP_ERR_IO;
        }
        s_page[p].valid = 0u;
        s_page[p].count = 0u;
        s_page[p].seq = 0u;
    }
    s_cur = 0u;
    s_cur_idx = 0u;
    s_total = 0u;
    LOG_I("log cleared");
    return APP_OK;
}

void log_ring_stat(log_ring_stat_t *out)
{
    uint8_t p;
    uint8_t used = 0u;

    if (out == NULL) {
        return;
    }
    for (p = 0; p < LOG_PAGES; p++) {
        if (s_page[p].valid && s_page[p].count > 0u) {
            used++;
        }
    }
    out->pages_used = used;
    out->cur_page   = s_cur;
    out->cur_index  = (uint8_t)s_cur_idx;
    out->total      = s_total;
    out->erases     = s_erases;
}
