/*
 * fmt.c —— 极简 snprintf 实现（见 fmt.h 的说明）
 */
#include "fmt.h"

typedef struct {
    char  *buf;
    size_t cap;
    size_t pos;         /* 已经"写"出的字符数（含被截断的） */
} sink_t;

static void sink_ch(sink_t *s, char c)
{
    if (s->buf && s->cap && (s->pos + 1u) < s->cap) {
        s->buf[s->pos] = c;
    }
    s->pos++;
}

static void sink_str(sink_t *s, const char *p, size_t n)
{
    while (n--) {
        sink_ch(s, *p++);
    }
}

static void sink_pad(sink_t *s, char c, int n)
{
    while (n-- > 0) {
        sink_ch(s, c);
    }
}

/* 无符号转字符串，返回长度；buf 至少 33 字节 */
static size_t utoa(uint32_t v, char *buf, uint32_t base, int upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[33];
    size_t n = 0, i;

    if (v == 0u) {
        buf[0] = '0';
        return 1u;
    }
    while (v) {
        tmp[n++] = digits[v % base];
        v /= base;
    }
    for (i = 0; i < n; i++) {
        buf[i] = tmp[n - 1u - i];
    }
    return n;
}

static void emit_number(sink_t *s, uint32_t v, uint32_t base, int upper,
                        int width, int zero_pad, int left, const char *prefix)
{
    char num[36];
    size_t n;
    int plen = 0;

    n = utoa(v, num, base, upper);
    while (prefix && prefix[plen]) {
        plen++;
    }

    if (!left && !zero_pad && width > (int)n + plen) {
        sink_pad(s, ' ', width - (int)n - plen);
    }
    if (prefix) {
        sink_str(s, prefix, (size_t)plen);
    }
    if (!left && zero_pad && width > (int)n + plen) {
        sink_pad(s, '0', width - (int)n - plen);
    }
    sink_str(s, num, n);
    if (left && width > (int)n + plen) {
        sink_pad(s, ' ', width - (int)n - plen);
    }
}

size_t fmt_vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap)
{
    sink_t s;
    const char *p = fmt;

    s.buf = buf;
    s.cap = cap;
    s.pos = 0;

    if (cap == 0u) {
        s.buf = NULL;
    }

    while (p && *p) {
        if (*p != '%') {
            sink_ch(&s, *p++);
            continue;
        }
        p++;                            /* 跳过 '%' */

        {
            int left = 0, zero = 0, width = 0, is_long = 0;
            const char *spec;

            if (*p == '-') { left = 1; p++; }
            if (*p == '0') { zero = 1; p++; }
            while (*p >= '0' && *p <= '9') {
                width = width * 10 + (*p - '0');
                p++;
            }
            if (*p == 'l') { is_long = 1; p++; }
            if (*p == 'h') { p++; if (*p == 'h') { p++; } }

            spec = p;
            if (*p == 0) {
                break;
            }
            p++;

            switch (*spec) {
            case 'd':
            case 'i': {
                int32_t v = is_long ? (int32_t)va_arg(ap, long)
                                    : (int32_t)va_arg(ap, int);
                const char *sign = "";
                uint32_t uv;
                if (v < 0) {
                    sign = "-";
                    uv = (uint32_t)(-(v + 1)) + 1u;
                } else {
                    uv = (uint32_t)v;
                }
                if (zero && (width > 0)) {
                    /* 负数 + 零填充：符号在前，0 在中间 */
                    char num[36];
                    size_t n = utoa(uv, num, 10, 0);
                    int total = (int)n + (sign[0] ? 1 : 0);
                    if (!left) {
                        sink_str(&s, sign, (size_t)(sign[0] ? 1 : 0));
                        sink_pad(&s, '0', width - total);
                        sink_str(&s, num, n);
                    } else {
                        sink_str(&s, sign, (size_t)(sign[0] ? 1 : 0));
                        sink_str(&s, num, n);
                        sink_pad(&s, ' ', width - total);
                    }
                } else {
                    emit_number(&s, uv, 10u, 0, width, 0, left, sign);
                }
                break;
            }
            case 'u': {
                uint32_t v = is_long ? (uint32_t)va_arg(ap, unsigned long)
                                     : (uint32_t)va_arg(ap, unsigned int);
                emit_number(&s, v, 10u, 0, width, zero, left, NULL);
                break;
            }
            case 'x':
            case 'X': {
                uint32_t v = is_long ? (uint32_t)va_arg(ap, unsigned long)
                                     : (uint32_t)va_arg(ap, unsigned int);
                emit_number(&s, v, 16u, (*spec == 'X'), width, zero, left, NULL);
                break;
            }
            case 'p': {
                uint32_t v = (uint32_t)(uintptr_t)va_arg(ap, void *);
                emit_number(&s, v, 16u, 0, width ? width : 8, 1, left, "0x");
                break;
            }
            case 'c': {
                char c = (char)va_arg(ap, int);
                if (!left) {
                    sink_pad(&s, ' ', width - 1);
                }
                sink_ch(&s, c);
                if (left) {
                    sink_pad(&s, ' ', width - 1);
                }
                break;
            }
            case 's': {
                const char *str = va_arg(ap, const char *);
                size_t n;
                if (str == NULL) {
                    str = "(null)";
                }
                n = 0;
                while (str[n]) {
                    n++;
                }
                if (!left) {
                    sink_pad(&s, ' ', width - (int)n);
                }
                sink_str(&s, str, n);
                if (left) {
                    sink_pad(&s, ' ', width - (int)n);
                }
                break;
            }
            case '%':
            default:
                sink_ch(&s, *spec);
                break;
            }
        }
    }

    if (buf && cap) {
        size_t end = (s.pos < cap) ? s.pos : (cap - 1u);
        buf[end] = '\0';
    }
    return s.pos;
}

size_t fmt_snprintf(char *buf, size_t cap, const char *fmt, ...)
{
    va_list ap;
    size_t n;

    va_start(ap, fmt);
    n = fmt_vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return n;
}

size_t fmt_strcpy(char *dst, size_t cap, const char *src)
{
    size_t i = 0u;

    if (dst == NULL || cap == 0u) {
        return 0u;
    }
    if (src) {
        while ((i + 1u) < cap && src[i]) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
    return i;
}