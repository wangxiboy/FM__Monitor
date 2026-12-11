/*
 * mid_time.h —— 时间基准
 * ============================================================================
 * 为什么需要它：
 *   "夜间时段出现"是判定黑电台最关键的一条依据，没有可信时间这条判据就不成立。
 *
 * 本设计不依赖外部 RTC 晶振（蓝色最小系统板上 32.768kHz 经常是空焊的）：
 *   - 上电后先用运行秒数兜底；
 *   - 联网成功后用 ESP8266 的 SNTP 取一次真实时间（AT+CIPSNTPTIME?）；
 *   - 之后每小时对一次，漂移超过 2 秒才校正，避免时间来回跳。
 * ============================================================================
 */
#ifndef MID_TIME_H
#define MID_TIME_H

#include <stdint.h>

int      mid_time_init(void);
uint32_t mid_time_now(void);                /* Unix 秒；未对时则返回上电秒数 */
int      mid_time_is_synced(void);
int      mid_time_set_unix(uint32_t unix_s);
uint8_t  mid_time_hour(void);               /* 0~23 */
int      mid_time_is_night(void);           /* 落在 FM_NIGHT_START_H ~ END_H */
int      mid_time_in_window(uint8_t t_start, uint8_t t_end);
void     mid_time_str(char *buf, uint32_t cap);

#endif /* MID_TIME_H */
