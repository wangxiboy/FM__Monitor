/*
 * log.h —— 分级日志（串口输出，前缀带毫秒时间戳与模块名）
 * ============================================================================
 * 用法（每个 .c 文件开头定义自己的 TAG）：
 *     #define LOG_TAG "SCAN"
 *     LOG_I("start, period=%us", period);
 *
 * 级别：E 错误 / W 警告 / I 信息 / D 调试。发行版把 LOG_MIN_LEVEL 提到 2，
 * D 级整体消失，不占 Flash 也不占串口带宽。
 * ============================================================================
 */
#ifndef LOG_H
#define LOG_H

#include <stdint.h>
#include "app_config.h"

#define LOG_LVL_ERROR   0
#define LOG_LVL_WARN    1
#define LOG_LVL_INFO    2
#define LOG_LVL_DEBUG   3

#ifndef LOG_MIN_LEVEL
#define LOG_MIN_LEVEL   LOG_LVL_INFO
#endif

void log_init(void);
void log_putc(char c);
void log_write(const char *s, uint32_t n);
void log_printf(char lvl, const char *tag, const char *fmt, ...);

#define LOG_E(fmt, ...)  do { if (LOG_MIN_LEVEL >= LOG_LVL_ERROR) \
        log_printf('E', LOG_TAG, fmt, ##__VA_ARGS__); } while (0)
#define LOG_W(fmt, ...)  do { if (LOG_MIN_LEVEL >= LOG_LVL_WARN) \
        log_printf('W', LOG_TAG, fmt, ##__VA_ARGS__); } while (0)
#define LOG_I(fmt, ...)  do { if (LOG_MIN_LEVEL >= LOG_LVL_INFO) \
        log_printf('I', LOG_TAG, fmt, ##__VA_ARGS__); } while (0)
#define LOG_D(fmt, ...)  do { if (LOG_MIN_LEVEL >= LOG_LVL_DEBUG) \
        log_printf('D', LOG_TAG, fmt, ##__VA_ARGS__); } while (0)

/* 带十六进制转储的辅助 */
void log_hexdump(const char *tag, const void *data, uint32_t len);

#endif /* LOG_H */
