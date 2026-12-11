/*
 * bsp_esp8266.h —— ESP-01S（ESP8266 + AT 固件）驱动
 * ============================================================================
 * 硬件要点（图上那种 8 针 ESP-01S）：
 *   3V3 / GND / TX / RX / CH_PD(EN) / RST / GPIO0 / GPIO2
 *   - 供电必须 3.3V 且能给到 300mA 峰值，用最小系统板那一路 LDO 带它必重启；
 *   - CH_PD 必须拉高才工作；GPIO0 悬空或拉高才是正常运行模式（拉低进下载模式）；
 *   - 出厂固件波特率多为 115200，老版本可能是 9600 —— 本驱动会自动探测；
 *   - 上电会先吐一串乱码 boot 信息，行匹配器必须能跳过它。
 *
 * 这一层只负责"把 AT 指令发出去、把响应变成状态"，业务节拍在 mid_net_at.c。
 * 全部非阻塞：esp_poll() 每 100ms 调一次就够。
 * ============================================================================
 */
#ifndef BSP_ESP8266_H
#define BSP_ESP8266_H

#include <stdint.h>
#include "common.h"

typedef enum {
    ESP_ST_DOWN = 0,
    ESP_ST_RESET,
    ESP_ST_WAIT_AT,
    ESP_ST_JOIN,
    ESP_ST_TCP,
    ESP_ST_ONLINE,
    ESP_ST_BACKOFF,
} esp_state_t;

int         esp_init(void);
void        esp_poll(void);

esp_state_t esp_state(void);
int         esp_is_online(void);
const char *esp_state_str(void);

int         esp_config(const char *ssid, const char *pass,
                       const char *server_ip, uint16_t port);
int         esp_send(const uint8_t *p, uint16_t n);

/* 取一条已经完整收到的下行数据（+IPD），返回长度，0 表示没有 */
uint16_t    esp_recv(uint8_t *p, uint16_t max);

/* 统计，用于 OLED/日志/报告里的"丢包率" */
typedef struct {
    uint32_t tx_frames;
    uint32_t rx_frames;
    uint32_t errors;
    uint32_t reconnects;
    uint32_t drops;
} esp_stat_t;

void        esp_stat(esp_stat_t *out);

#endif /* BSP_ESP8266_H */
