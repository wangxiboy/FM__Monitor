/*
 * bsp_sdcard.c —— SD 卡扇区读写（SPI 模式）
 * ============================================================================
 * 目前只实现了"能否就绪"与扇区读写，够写裸数据、也够给 FatFs 做 diskio。
 *
 * 卡初始化流程（SPI 模式标准流程，缺一步就会初始化失败）：
 *   1. 上电后给至少 74 个时钟（CS 高）让卡进入 SPI 模式
 *   2. CMD0  → 复位，进 idle
 *   3. CMD8  → 电压/版本协商
 *   4. CMD55 + ACMD41 循环 → 直到 OCR 的 busy 位为 0
 *   5. CMD58 → 读 OCR 判断是否 SDHC（用扇区地址还是字节地址）
 *   6. CMD16 → 设扇区长度 512（SDHC 可跳过）
 * ============================================================================
 */
#define LOG_TAG "SD"

#include "bsp_sdcard.h"
#include "hw_port.h"
#include "os_port.h"
#include "log.h"

#if FM_ENABLE_SD

#define SD_CMD0     0u
#define SD_CMD8     8u
#define SD_CMD16    16u
#define SD_CMD17    17u
#define SD_CMD24    24u
#define SD_CMD55    55u
#define SD_CMD58    58u
#define SD_ACMD41   41u
#define SD_TOKEN    0xFEu
#define SD_DUMMY    0xFFu

static uint8_t  s_ready;
static uint8_t  s_sdhc;
static uint32_t s_sectors;

static uint8_t spi_byte(uint8_t tx)
{
    uint8_t rx = 0xFFu;
    (void)hw_spi_xfer(&tx, &rx, 1u);
    return rx;
}

static void spi_cs(int level)
{
    hw_spi_cs(level);
    (void)spi_byte(SD_DUMMY);
}

/* 发一条命令，返回 R1；CMD8/CMD58 额外读 4 字节到 r7 */
static uint8_t sd_send_cmd(uint8_t cmd, uint32_t arg, uint8_t *r7)
{
    uint8_t  r1;
    int      i;

    (void)spi_byte(SD_DUMMY);
    (void)spi_byte((uint8_t)(0x40u | cmd));
    (void)spi_byte((uint8_t)(arg >> 24));
    (void)spi_byte((uint8_t)(arg >> 16));
    (void)spi_byte((uint8_t)(arg >> 8));
    (void)spi_byte((uint8_t)(arg));

    /* CMD0/CMD8 的 CRC 有固定值，其余置 0x01 也够用 */
    if (cmd == SD_CMD0) {
        (void)spi_byte(0x95u);
    } else if (cmd == SD_CMD8) {
        (void)spi_byte(0x87u);
    } else {
        (void)spi_byte(0x01u);
    }

    for (i = 0; i < 10; i++) {
        r1 = spi_byte(SD_DUMMY);
        if ((r1 & 0x80u) == 0u) {
            break;
        }
    }
    if (r7 && (cmd == SD_CMD8 || cmd == SD_CMD58)) {
        for (i = 0; i < 4; i++) {
            r7[i] = spi_byte(SD_DUMMY);
        }
    }
    return r1;
}

static int sd_wait_token(uint32_t timeout_ms)
{
    uint32_t t = os_millis();
    while ((os_millis() - t) < timeout_ms) {
        if (spi_byte(SD_DUMMY) == SD_TOKEN) {
            return 0;
        }
    }
    return -1;
}

int bsp_sd_init(void)
{
    uint8_t  r1;
    uint8_t  r7[4];
    uint32_t t0;
    int      i;

    s_ready = 0u;
    s_sdhc = 0u;
    s_sectors = 0u;

    /* SD 规范要求初始化全程 SCK ≤ 400kHz（CMD0/CMD8/ACMD41 都在这段里）。
     * 9MHz 下大部分卡直接不理，表现为 CMD0 超时。 */
    hw_spi_slow(1);

    /* 1. 至少 74 个时钟 */
    spi_cs(0);
    for (i = 0; i < 10; i++) {
        (void)spi_byte(SD_DUMMY);
    }
    spi_cs(1);

    /* 2. CMD0 */
    spi_cs(0);
    for (i = 0; i < 10 && sd_send_cmd(SD_CMD0, 0u, NULL) != 0x01u; i++) {
        os_delay_ms(10);
    }
    spi_cs(1);

    /* 3. CMD8 */
    spi_cs(0);
    r1 = sd_send_cmd(SD_CMD8, 0x000001AAu, r7);
    spi_cs(1);
    if (r1 == 0x01u) {
        /* v2 以上的卡，支持 CMD8 */
    }

    /* 4. ACMD41 循环 */
    t0 = os_millis();
    do {
        spi_cs(0);
        (void)sd_send_cmd(SD_CMD55, 0u, NULL);
        r1 = sd_send_cmd(SD_ACMD41, 0x40000000u, NULL);
        spi_cs(1);
        if (r1 == 0x00u) {
            break;
        }
        os_delay_ms(20);
    } while ((os_millis() - t0) < 2000u);

    if (r1 != 0x00u) {
        LOG_W("init failed at ACMD41 (r1=0x%02X)", r1);
        return APP_ERR_TIMEOUT;
    }

    /* 5. CMD58 判断 SDHC */
    spi_cs(0);
    r1 = sd_send_cmd(SD_CMD58, 0u, r7);
    spi_cs(1);
    if (r1 == 0x00u && (r7[0] & 0x40u)) {
        s_sdhc = 1u;
    } else {
        spi_cs(0);
        (void)sd_send_cmd(SD_CMD16, 512u, NULL);
        spi_cs(1);
    }

    hw_spi_slow(0);             /* 就绪后提到 9MHz 读写 */

    s_ready = 1u;
    LOG_I("ready (%s)", s_sdhc ? "SDHC, sector addressing" : "SDSC, byte addressing");
    return APP_OK;
}

int bsp_sd_ready(void)
{
    return s_ready ? 1 : 0;
}

uint32_t bsp_sd_sectors(void)
{
    return s_sectors;
}

int bsp_sd_read(uint32_t lba, uint8_t *buf)
{
    uint16_t i;

    if (!s_ready || buf == NULL) {
        return APP_ERR;
    }
    spi_cs(0);
    if (sd_send_cmd(SD_CMD17, s_sdhc ? lba : lba * 512u, NULL) != 0x00u) {
        spi_cs(1);
        return APP_ERR_IO;
    }
    if (sd_wait_token(200u) != 0) {
        spi_cs(1);
        return APP_ERR_TIMEOUT;
    }
    for (i = 0; i < BSP_SD_SECTOR_SIZE; i++) {
        buf[i] = spi_byte(SD_DUMMY);
    }
    (void)spi_byte(SD_DUMMY);
    (void)spi_byte(SD_DUMMY);
    spi_cs(1);
    return APP_OK;
}

int bsp_sd_write(uint32_t lba, const uint8_t *buf)
{
    uint16_t i;
    uint8_t  resp;

    if (!s_ready || buf == NULL) {
        return APP_ERR;
    }
    spi_cs(0);
    if (sd_send_cmd(SD_CMD24, s_sdhc ? lba : lba * 512u, NULL) != 0x00u) {
        spi_cs(1);
        return APP_ERR_IO;
    }
    (void)spi_byte(SD_DUMMY);
    (void)spi_byte(SD_TOKEN);
    for (i = 0; i < BSP_SD_SECTOR_SIZE; i++) {
        (void)spi_byte(buf[i]);
    }
    (void)spi_byte(SD_DUMMY);
    (void)spi_byte(SD_DUMMY);

    resp = (uint8_t)(spi_byte(SD_DUMMY) & 0x1Fu);
    spi_cs(1);
    if (resp != 0x05u) {
        LOG_W("write resp 0x%02X", resp);
        return APP_ERR_IO;
    }
    /* 等内部编程完成（忙时读到 0x00） */
    {
        uint32_t t = os_millis();
        while (spi_byte(SD_DUMMY) == 0x00u) {
            if ((os_millis() - t) > 200u) {
                return APP_ERR_TIMEOUT;
            }
        }
    }
    return APP_OK;
}

#else   /* FM_ENABLE_SD == 0 */

int      bsp_sd_init(void) { return APP_ERR_UNSUP; }
int      bsp_sd_ready(void) { return 0; }
int      bsp_sd_read(uint32_t lba, uint8_t *buf) { (void)lba; (void)buf; return APP_ERR_UNSUP; }
int      bsp_sd_write(uint32_t lba, const uint8_t *buf) { (void)lba; (void)buf; return APP_ERR_UNSUP; }
uint32_t bsp_sd_sectors(void) { return 0u; }

#endif /* FM_ENABLE_SD */
