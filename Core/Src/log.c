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
    /* 只用一个行缓冲：先写时间戳/级别/模块前缀，再把正文直接格式化到后半段。
     * 原来的写法有 body[128] + line[160] 两个数组，整个 log 调用链的栈深是
     * 336(log_printf) + 16(fmt_snprintf) + 168(fmt_vsnprintf) + 108(emit_number)
     * = 628 字节，把 UI/AUDIO 这类小栈任务直接打穿。改成一个缓冲后省 ~130B。 */
    char line[FM_LOG_LINE_MAX + 32u];
    va_list ap;
    uint32_t ms = os_millis();
    size_t n;
    size_t rem;
    size_t m;

    n = fmt_snprintf(line, sizeof(line), "[%5lu.%03lu] %c/%-5s ",
                     (unsigned long)(ms / 1000u),
                     (unsigned long)(ms % 1000u),
                     lvl,
                     (tag && tag[0]) ? tag : "-");
    if (n > (sizeof(line) - 3u)) {
        n = sizeof(line) - 3u;          /* 至少给正文、\r、\n 留 3 个字节 */
    }
    rem = sizeof(line) - n - 2u;        /* 预留 \r \n 和结尾 0 */
    va_start(ap, fmt);
    m = fmt_vsnprintf(line + n, rem, fmt, ap);
    va_end(ap);
    if (m > (rem - 1u)) {
        m = rem - 1u;                   /* 截断时缓冲区里只有 rem-1 个有效字符 */
    }
    n += m;
    line[n++] = '\r';
    line[n++] = '\n';
    line[n] = '\0';
    log_write(line, (uint32_t)n);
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
