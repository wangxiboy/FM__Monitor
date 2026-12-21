/*
 * bsp_flash.c —— 内部 Flash 数据区实现
 * ============================================================================
 * 掉电安全的全部秘密不在这里，而在调用方（mid_station_db.c 的 A/B 双页）。
 * 这一层只保证三件事：
 *   1. 地址越界一律拒绝，绝不写坏代码区；
 *   2. 擦除/写入前后不喂狗 —— 喂狗是调用方的事（驱动不该知道看门狗存在）；
 *   3. 写完能立刻回读比对。
 * ============================================================================
 */
#define LOG_TAG "FLASH"

#include "bsp_flash.h"
#include "hw_port.h"
#include "common.h"
#include "log.h"

static int addr_ok(uint32_t addr, uint32_t n)
{
    if (addr < BSP_FLASH_BASE) {
        return 0;
    }
    /* 允许 n==0：白名单为空（s_cnt==0）时 db_save 会以长度 0 写/校验条目区。
     * 以前这里直接拒绝 0 长度，导致"空白名单时保存网络配置"永远失败：
     *   E/FLASH write bad range 0x0800e010 + 0
     *   E/DB    write page 1 failed
     * 0 长度操作本身就是空操作，放行即可。 */
    if ((addr + n) > BSP_FLASH_END) {
        return 0;
    }
    return 1;
}

int bsp_flash_erase_page(uint32_t addr)
{
    if (addr < BSP_FLASH_BASE || addr >= BSP_FLASH_END ||
        (addr % BSP_FLASH_PAGE) != 0u) {
        LOG_E("erase bad addr 0x%08lx", (unsigned long)addr);
        return APP_ERR_PARAM;
    }
    return (hw_flash_erase_page(addr) == 0) ? APP_OK : APP_ERR_IO;
}

int bsp_flash_write(uint32_t addr, const void *p, uint32_t n)
{
    if (p == NULL || !addr_ok(addr, n)) {
        LOG_E("write bad range 0x%08lx + %lu", (unsigned long)addr,
              (unsigned long)n);
        return APP_ERR_PARAM;
    }
    return (hw_flash_write(addr, p, n) == 0) ? APP_OK : APP_ERR_IO;
}

int bsp_flash_read(uint32_t addr, void *p, uint32_t n)
{
    if (p == NULL || !addr_ok(addr, n)) {
        return APP_ERR_PARAM;
    }
    hw_flash_read(addr, p, n);
    return APP_OK;
}

int bsp_flash_is_blank(uint32_t addr, uint32_t n)
{
    uint32_t i;
    if (!addr_ok(addr, n)) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (*(const uint8_t *)(addr + i) != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------ CRC */
uint16_t bsp_crc16_update(uint16_t crc, const void *data, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t i;
    uint8_t  b;

    for (i = 0; i < n; i++) {
        crc ^= (uint16_t)((uint16_t)p[i] << 8);
        for (b = 0; b < 8u; b++) {
            if (crc & 0x8000u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

uint16_t bsp_crc16(const void *data, uint32_t n)
{
    return bsp_crc16_update(0xFFFFu, data, n);
}

uint32_t bsp_crc32(const void *data, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t i;
    uint8_t  b;

    for (i = 0; i < n; i++) {
        crc ^= p[i];
        for (b = 0; b < 8u; b++) {
            if (crc & 1u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}
