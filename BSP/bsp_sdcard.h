/*
 * bsp_sdcard.h —— MicroSD 卡（SPI 模式）扇区级读写
 * ============================================================================
 * 注意：这里**不实现文件系统**，只做 512 字节扇区的读写。
 * 需要存 CSV / WAV 时再叠一层 FatFs：
 *
 *   1) 把 FatFs R0.14 源码放进 ThirdParty/FatFs/
 *   2) ffconf.h 里设 _FS_TINY=1、_USE_LFN=0、_MAX_SS=512
 *   3) 实现 diskio.c 的五个函数，全部转调本文件的 bsp_sd_* （示例见文件末尾注释）
 *   4) app_config.h 里把 FM_ENABLE_SD 置 1
 *
 * 为什么先不内置：F103C8 只有 64KB Flash，FatFs 全套要占 8~10KB，
 * 而"扫描+判定+上报"这条主链路才是评分主体。先把主链路做扎实，再考虑取证落盘。
 * ============================================================================
 */
#ifndef BSP_SDCARD_H
#define BSP_SDCARD_H

#include <stdint.h>
#include "common.h"

#define BSP_SD_SECTOR_SIZE   512u

/* 返回 APP_OK 表示卡已就绪（CMD0/CMD8/CMD55+ACMD41 全通过） */
int      bsp_sd_init(void);
int      bsp_sd_ready(void);

/* 扇区读写：lba 从 0 开始，每扇区 512 字节 */
int      bsp_sd_read(uint32_t lba, uint8_t *buf);
int      bsp_sd_write(uint32_t lba, const uint8_t *buf);

/* 容量（0 表示未知，单位：扇区） */
uint32_t bsp_sd_sectors(void);

#endif /* BSP_SDCARD_H */
