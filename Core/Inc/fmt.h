/*
 * fmt.h —— 极简格式化输出（替代 newlib 的 printf 家族）
 * ============================================================================
 * 为什么不用标准库 printf：
 *   1) 完整 newlib 的 printf 带浮点支持，Flash 要占 10 KB 以上，
 *      而 F103C8 只有 64 KB，还要塞 FreeRTOS 和协议栈；
 *   2) Keil 里要用 printf 得开 MicroLIB 或在魔术棒里勾选项，换个组员的电脑就编不过；
 *   3) 自己实现一份，Keil / GCC / IAR 表现完全一致。
 *
 * 支持：%d %i %u %x %X %p %s %c %% ，宽度（含前导零）与左对齐 '-'
 *      长度修饰符 l（long）。不支持浮点（%f）——本项目不需要，也不该在单片机上用。
 * ============================================================================
 */
#ifndef FMT_H
#define FMT_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* 返回"本应写入的字符数"（不含结尾 0），与 snprintf 语义一致 */
size_t fmt_vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap);
size_t fmt_snprintf(char *buf, size_t cap, const char *fmt, ...);

/* 安全字符串拷贝（一定结尾 0，返回实际拷贝长度）。用于配置字符串落库。 */
size_t fmt_strcpy(char *dst, size_t cap, const char *src);

#endif /* FMT_H */
