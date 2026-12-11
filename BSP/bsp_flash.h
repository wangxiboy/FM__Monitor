/*
 * bsp_flash.h —— 内部 Flash 数据区读写 + 校验工具
 * ============================================================================
 * 只提供四种操作：擦一页、写一段、读一段、校验（CRC16/32）。
 * "哪一页该写"、"双页怎么轮换"是 MID 层的策略，不在这一层。
 *
 * 硬性约束（写在函数里，越界直接返回错误，不许悄悄写坏别的地方）：
 *   - 只能操作 0x0800E000 ~ 0x0800FFFF（链接脚本已把这 8KB 从代码区摘出来）
 *   - 页大小 1KB，擦除只能整页
 *   - 写之前必须已擦除；写之后建议回读校验
 * ============================================================================
 */
#ifndef BSP_FLASH_H
#define BSP_FLASH_H

#include <stdint.h>

#define BSP_FLASH_BASE      0x0800E000u
#define BSP_FLASH_END       0x08010000u
#define BSP_FLASH_PAGE      1024u

int      bsp_flash_erase_page(uint32_t addr);
int      bsp_flash_write(uint32_t addr, const void *p, uint32_t n);
int      bsp_flash_read(uint32_t addr, void *p, uint32_t n);

/* 判断一段区域是否全 0xFF（空白页） */
int      bsp_flash_is_blank(uint32_t addr, uint32_t n);

/* 校验工具：CRC16-CCITT（多项式 0x1021，初值 0xFFFF），与上位机 Python 端一致 */
uint16_t bsp_crc16(const void *data, uint32_t n);
uint16_t bsp_crc16_update(uint16_t crc, const void *data, uint32_t n);
uint32_t bsp_crc32(const void *data, uint32_t n);

#endif /* BSP_FLASH_H */
