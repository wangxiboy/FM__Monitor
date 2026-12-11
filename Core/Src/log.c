/*
 * log.c —— 串口日志实现
 * ============================================================================
 * 输出格式：  [   12.345] I/SCAN  start, period=300s
 *               毫秒时间戳  级别/模块   正文
 *
 * 注意：
 *   - 这里用的是自己的 fmt_snprintf，不依赖 newlib / MicroLIB，换 IDE 表现一致；
 *   - 发送是阻塞的，所以中断里不要调用 LOG_xxx；
 *   - 想知道更细的过程，把 LOG_MIN_LEVEL 调到 LOG_LVL_DEBUG。
 * ============================================================================
 */
#include <stdarg.h>

#include "log.h"
#include "fmt.h"
#include "hw_port.h"
#include "os_port.h"

#define LOG_TAG "LOG"

void log_init(void)
{
    hw_uart_flush_rx(HW_UART_DEBUG);
}

void log_write(const char *s, uint32_t n)
{
    if (s && n) {
        (void)hw_uart_write(HW_UART_DEBUG, (const uint8_t *)s, n);
    }
}

void log_putc(char c)
{
    (void)hw_uart_write(HW_UART_DEBUG, (const uint8_t *)&c, 1u);
}

void log_printf(char lvl, const char *tag, const char *fmt, ...)
{
    char body[FM_LOG_LINE_MAX];
    char line[FM_LOG_LINE_MAX + 32u];
    va_list ap;
    uint32_t ms = os_millis();
    size_t len;

    va_start(ap, fmt);
    (void)fmt_vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    len = fmt_snprintf(line, sizeof(line), "[%5lu.%03lu] %c/%-5s %s\r\n",
                       (unsigned long)(ms / 1000u),
                       (unsigned long)(ms % 1000u),
                       lvl,
                       (tag && tag[0]) ? tag : "-",
                       body);
    if (len > sizeof(line)) {
        len = sizeof(line);
    }
    log_write(line, (uint32_t)len);
}

void log_hexdump(const char *tag, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    char line[96];
    char hex[4];
    uint32_t i, j;
    size_t n;

    if (data == NULL) {
        return;
    }
    for (i = 0; i < len; i += 16u) {
        n = fmt_snprintf(line, sizeof(line), "%s %04lx:", tag ? tag : "HEX",
                         (unsigned long)i);
        for (j = 0; j < 16u && (i + j) < len; j++) {
            (void)fmt_snprintf(hex, sizeof(hex), " %02x", p[i + j]);
            if ((n + 3u) >= sizeof(line)) {
                break;
            }
            line[n++] = hex[0];
            line[n++] = hex[1];
            line[n++] = hex[2];
        }
        line[n++] = '\r';
        line[n++] = '\n';
        line[n]   = '\0';
        log_write(line, (uint32_t)n);
    }
}
