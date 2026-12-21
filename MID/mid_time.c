/*
 * mid_time.c —— 软时钟实现
 */
#define LOG_TAG "TIME"

#include "mid_time.h"
#include "app_config.h"
#include "common.h"
#include "fmt.h"
#include "os_port.h"
#include "log.h"

static uint32_t s_unix_base;        /* 对时那一刻的 Unix 秒       */
static uint32_t s_uptime_base;      /* 对时那一刻的上电秒数       */
static uint8_t  s_synced;

int mid_time_init(void)
{
    s_unix_base   = 0u;
    s_uptime_base = os_uptime_s();
    s_synced      = 0u;
    return APP_OK;
}

uint32_t mid_time_now(void)
{
    uint32_t up = os_uptime_s();
    if (!s_synced) {
        return up;                  /* 没对过时就返回运行了多久 */
    }
    return s_unix_base + (up - s_uptime_base);
}

int mid_time_is_synced(void)
{
    return s_synced ? 1 : 0;
}

int mid_time_set_unix(uint32_t unix_s)
{
    uint32_t cur;
    uint32_t diff;

    if (unix_s < 1600000000u) {     /* 2020-09 之前，一定是对时失败 */
        return APP_ERR_PARAM;
    }
    cur = mid_time_now();
    if (s_synced) {
        diff = (unix_s > cur) ? (unix_s - cur) : (cur - unix_s);
        if (diff < 2u) {            /* 差一两秒就别折腾，避免时间反复往回跳 */
            return APP_OK;
        }
    }
    s_unix_base   = unix_s;
    s_uptime_base = os_uptime_s();
    s_synced      = 1u;
    LOG_I("time synced, unix=%lu", (unsigned long)unix_s);
    return APP_OK;
}

uint8_t mid_time_hour(void)
{
    uint32_t t = mid_time_now();
    /* 未对时时区无意义；此时按"运行到第几个小时"粗算，仅用于日志。
     * 对过时后要转成北京时间（UTC+8）再判昼夜/播出时段。 */
    if (s_synced) {
        t += (uint32_t)FM_TZ_OFFSET_H * 3600u;
    }
    return (uint8_t)((t / 3600u) % 24u);
}

int mid_time_is_night(void)
{
    uint8_t h = mid_time_hour();
    if (FM_NIGHT_START_H <= FM_NIGHT_END_H) {
        return (h >= FM_NIGHT_START_H && h < FM_NIGHT_END_H) ? 1 : 0;
    }
    return (h >= FM_NIGHT_START_H || h < FM_NIGHT_END_H) ? 1 : 0;
}

int mid_time_in_window(uint8_t t_start, uint8_t t_end)
{
    uint8_t h = mid_time_hour();
    if (t_start == t_end) {
        return 1;                   /* 全天 */
    }
    if (t_start < t_end) {
        return (h >= t_start && h < t_end) ? 1 : 0;
    }
    return (h >= t_start || h < t_end) ? 1 : 0;     /* 跨零点 */
}

void mid_time_str(char *buf, uint32_t cap)
{
    uint32_t t = mid_time_now();
    uint32_t days, rem, hh, mm, ss;

    if (buf == NULL || cap == 0u) {
        return;
    }
    if (s_synced) {
        t += (uint32_t)FM_TZ_OFFSET_H * 3600u;   /* 显示北京时间 */
    }
    days = t / 86400u;
    rem  = t % 86400u;
    hh   = rem / 3600u;
    mm   = (rem % 3600u) / 60u;
    ss   = rem % 60u;
    if (s_synced) {
        (void)fmt_snprintf(buf, cap, "%luD %02lu:%02lu:%02lu",
                           (unsigned long)days, (unsigned long)hh,
                           (unsigned long)mm, (unsigned long)ss);
    } else {
        (void)fmt_snprintf(buf, cap, "UP %02lu:%02lu:%02lu",
                           (unsigned long)hh, (unsigned long)mm,
                           (unsigned long)ss);
    }
}
