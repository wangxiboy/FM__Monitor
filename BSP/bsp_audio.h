/*
 * bsp_audio.h —— 音频取证（TEA5767 模拟输出 → ADC 8kHz）
 * ============================================================================
 * 用途：告警时录 10 秒音频，作为"证据"。默认关闭（FM_ENABLE_AUDIO=0），
 * 因为需要 SD 卡配合落盘；打开后每片 256 字节由 DMA 半满/全满回调送上来。
 *
 * 硬件：TEA5767 音频输出 → 1uF 隔直 → 1.65V 偏置（两个 10k 分压 + 100nF）→ PA1
 * ============================================================================
 */
#ifndef BSP_AUDIO_H
#define BSP_AUDIO_H

#include <stdint.h>
#include "common.h"

typedef void (*audio_chunk_cb_t)(const uint8_t *buf, uint16_t len);

int  audio_init(void);
int  audio_start(audio_chunk_cb_t cb);
void audio_stop(void);
int  audio_is_running(void);
uint32_t audio_bytes(void);

#endif /* BSP_AUDIO_H */
