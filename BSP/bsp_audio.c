/*
 * bsp_audio.c —— 音频采集
 * ============================================================================
 * 中断里做的事越少越好：DMA 回调里只把 12 位样本压成 8 位，然后交给上层。
 * 落盘/上传必须在上层任务里做，绝不能在中断里碰 Flash 或串口。
 * ============================================================================
 */
#define LOG_TAG "AUDIO"

#include "bsp_audio.h"
#include "hw_port.h"
#include "os_port.h"
#include "log.h"

#if FM_ENABLE_AUDIO

static audio_chunk_cb_t s_cb;
static uint32_t s_bytes;
static uint8_t  s_running;

/* hw_port 的 DMA 中断会回调这个函数（在中断上下文） */
static void on_chunk(const uint8_t *buf, uint16_t len, void *user)
{
    (void)user;
    s_bytes += len;
    if (s_cb) {
        s_cb(buf, len);
    }
}

int audio_init(void)
{
    s_cb = NULL;
    s_bytes = 0u;
    s_running = 0u;
    return APP_OK;
}

int audio_start(audio_chunk_cb_t cb)
{
    if (s_running) {
        return APP_ERR_BUSY;
    }
    s_cb = cb;
    s_bytes = 0u;
    if (hw_adc_start(on_chunk, NULL) != 0) {
        LOG_E("adc start failed");
        return APP_ERR_IO;
    }
    s_running = 1u;
    LOG_I("capture start @%u Hz", FM_ADC_SAMPLE_HZ);
    return APP_OK;
}

void audio_stop(void)
{
    if (!s_running) {
        return;
    }
    hw_adc_stop();
    s_running = 0u;
    LOG_I("capture stop, %lu bytes", (unsigned long)s_bytes);
}

int audio_is_running(void)
{
    return s_running ? 1 : 0;
}

uint32_t audio_bytes(void)
{
    return s_bytes;
}

#else

int  audio_init(void) { return APP_OK; }
int  audio_start(audio_chunk_cb_t cb) { (void)cb; return APP_ERR_UNSUP; }
void audio_stop(void) { }
int  audio_is_running(void) { return 0; }
uint32_t audio_bytes(void) { return 0u; }

#endif /* FM_ENABLE_AUDIO */
