/*
 * syscalls.c —— newlib 系统调用桩
 * ============================================================================
 * 裸机上没有操作系统，printf / snprintf 需要的那些系统调用由这里兜底。
 * 只要 _write 指到串口，printf 就能用；其余一律返回失败，不实现文件系统。
 *
 * 为什么不直接用 --specs=nosys.specs：
 *   有些 arm-none-eabi 工具链（比如板卡厂商裁剪过的）根本没有带 nosys.specs，
 *   本文件自己实现一份，任何工具链、任何 IDE 都能链上。
 * ============================================================================
 */
/* Keil AC6（armclang）自带 C 库，没有 <sys/stat.h>，也不需要这些 newlib 桩。
 * 用 __ARMCC_VERSION 把它整个屏蔽掉，一份源码在两个工具链下都能用。 */
#if !defined(__ARMCC_VERSION)

#include <stddef.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "hw_port.h"

/* ------------------------------------------------------------ 串口输出 */
int _write(int fd, char *ptr, int len)
{
    (void)fd;
    if (ptr && len > 0) {
        (void)hw_uart_write(HW_UART_DEBUG, (const uint8_t *)ptr, (uint32_t)len);
    }
    return len;
}

/* ------------------------------------------------------------ 极小堆 */
/* 只给 newlib 内部偶尔用一下（比如 printf 的临时缓冲），不给 FreeRTOS 用 */
extern char end asm("end");
static char  *s_brk;
static char  *s_brk_max;
#define SYS_HEAP_SIZE  1024u

void *_sbrk(ptrdiff_t incr)
{
    char *prev;

    if (s_brk == NULL) {
        s_brk     = &end;
        s_brk_max = s_brk + SYS_HEAP_SIZE;
    }
    prev = s_brk;
    if ((s_brk + incr) > s_brk_max) {
        errno = ENOMEM;
        return (void *)-1;
    }
    s_brk += incr;
    return prev;
}

/* ------------------------------------------------------------ 其余桩 */
int _close(int fd)              { (void)fd; return -1; }
int _fstat(int fd, struct stat *st)
{
    (void)fd;
    if (st) {
        st->st_mode = S_IFCHR;   /* 当字符设备，printf 才不会去读文件大小 */
    }
    return 0;
}
int _isatty(int fd)             { (void)fd; return 1; }
int _lseek(int fd, int ptr, int dir) { (void)fd; (void)ptr; (void)dir; return 0; }
int _read(int fd, char *ptr, int len) { (void)fd; (void)ptr; (void)len; return 0; }
int _kill(int pid, int sig)     { (void)pid; (void)sig; errno = EINVAL; return -1; }
int _getpid(void)               { return 1; }
void _exit(int status)          { (void)status; for (;;) { } }

#endif /* !__ARMCC_VERSION */
