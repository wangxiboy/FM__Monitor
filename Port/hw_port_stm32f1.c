/*
 * hw_port_stm32f1.c —— hw_port.h 在 STM32F103x8/B（中容量）上的实现
 * ============================================================================
 * 这是全工程唯一直接操作 STM32 外设寄存器的文件（通过标准外设库）。
 * 换芯片时只重写本文件；BSP/MID/APP 一行不动。
 *
 * 外设分配：
 *   USART1  PA9/PA10   115200  调试口，printf 重定向，RX 中断进环形缓冲
 *   USART2  PA2/PA3    115200  ESP8266，RX 走 DMA1_CH6 循环模式
 *   I2C1    PB6/PB7    100k    TEA5767（硬件 I2C）
 *   GPIO    PB8/PB9            OLED（软件 I2C，与 FM 物理隔离）
 *   SPI1    PA5/6/7+PA4 9MHz   MicroSD（SPI 模式）
 *   ADC1    PA1        8kHz    TIM2_CC2 触发 + DMA1_CH1 双缓冲
 *   FLASH   0x0800E000        数据区：白名单 A/B 页 + 环形日志
 *   IWDG    LSI 40k           独立看门狗
 * ============================================================================
 */
#include "stm32f10x.h"
#include <string.h>

#include "hw_port.h"
#include "app_config.h"
#include "common.h"

/* ============================================================ 内部状态 */
static uint32_t s_sysclk = 72000000u;

/* DWT 周期计数器：直接按地址访问，不依赖 CMSIS 里 DWT 结构体是否可见 */
#define HW_DEMCR         (*(volatile uint32_t *)0xE000EDFCUL)
#define HW_DWT_CTRL      (*(volatile uint32_t *)0xE0001000UL)
#define HW_DWT_CYCCNT    (*(volatile uint32_t *)0xE0001004UL)

/* DWT 周期计数器：直接按地址访问，不依赖 CMSIS 里 DWT 结构体的可用性 */
#define HW_DEMCR         (*(volatile uint32_t *)0xE000EDFCUL)
#define HW_DWT_CTRL      (*(volatile uint32_t *)0xE0001000UL)
#define HW_DWT_CYCCNT    (*(volatile uint32_t *)0xE0001004UL)

/* 调试串口接收环形缓冲 */
#define DBG_RX_SIZE   256u
static volatile uint8_t  s_dbg_rx[DBG_RX_SIZE];
static volatile uint16_t s_dbg_rx_wr;
static volatile uint16_t s_dbg_rx_rd;

/* ESP8266 接收：DMA 循环 + 写指针推算 */
#define ESP_RX_SIZE   512u
static uint8_t  s_esp_rx[ESP_RX_SIZE];
static volatile uint16_t s_esp_rd;

/* ADC 双缓冲：只有 FM_ENABLE_AUDIO=1 时才需要，关掉时不要占 RAM */
#define AUDIO_DMA_CHUNK   256u
#if FM_ENABLE_AUDIO
static uint16_t s_adc_raw[AUDIO_DMA_CHUNK * 2u];
static uint8_t  s_adc_out[AUDIO_DMA_CHUNK];
static hw_adc_cb_t s_adc_cb;
static void       *s_adc_user;
#endif
#if FM_ENABLE_AUDIO
static volatile uint8_t s_adc_running;
#endif

/* ============================================================ 小工具 */
#define TIMEOUT_LOOP(us)   (((us) < 2u) ? 2u : ((us) * (s_sysclk / 1000000u) / 8u))

/* ============================================================ 时间 */
void hw_delay_us(uint32_t us)
{
    uint32_t start = HW_DWT_CYCCNT;
    uint32_t ticks = us * (s_sysclk / 1000000u);
    while ((HW_DWT_CYCCNT - start) < ticks) {
        __NOP();
    }
}

void hw_delay_ms(uint32_t ms)
{
    while (ms--) {
        hw_delay_us(1000u);
    }
}

uint32_t hw_cycles(void)
{
    return HW_DWT_CYCCNT;
}

/* ============================================================ 调试串口 */
static void dbg_rx_push(uint8_t c)
{
    uint16_t next = (uint16_t)((s_dbg_rx_wr + 1u) % DBG_RX_SIZE);
    if (next != s_dbg_rx_rd) {
        s_dbg_rx[s_dbg_rx_wr] = c;
        s_dbg_rx_wr = next;
    }
}

static void uart_gpio_init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_AFIO, ENABLE);

    /* USART1: PA9 TX(复用推挽) / PA10 RX(浮空输入) */
    gpio.GPIO_Pin   = GPIO_Pin_9;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin  = GPIO_Pin_10;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    /* USART2: PA2 TX / PA3 RX */
    gpio.GPIO_Pin   = GPIO_Pin_2;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin  = GPIO_Pin_3;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);
}

static void usart1_init(uint32_t baud)
{
    USART_InitTypeDef u;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);

    u.USART_BaudRate            = baud;
    u.USART_WordLength          = USART_WordLength_8b;
    u.USART_StopBits            = USART_StopBits_1;
    u.USART_Parity              = USART_Parity_No;
    u.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    u.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART1, &u);

    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);
    USART_Cmd(USART1, ENABLE);
}

static void usart2_init(uint32_t baud)
{
    USART_InitTypeDef u;
    DMA_InitTypeDef   dma;

    /* 原来写成 RCC_APB1PeriphClockCmd(... | RCC_AHBPeriph_DMA1) 是错的：
     * RCC_AHBPeriph_DMA1 的位值是 1，写进 APB1ENR 只是误开了 TIM2，
     * DMA1 的 AHB 时钟从来没开过（ADC 不开时），导致 CH6 的 CNDTR 读回 0，
     * hw_uart_read() 的 wr = 512 - 0 = 512 永远追不上 s_esp_rd，
     * esp_poll() 的 while 读空循环变成死循环把整个系统拖死。 */
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);

    u.USART_BaudRate            = baud;
    u.USART_WordLength          = USART_WordLength_8b;
    u.USART_StopBits            = USART_StopBits_1;
    u.USART_Parity              = USART_Parity_No;
    u.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    u.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART2, &u);

    /* RX: DMA1_CH6 循环模式，永久挂着，靠 NDTR 推算已收到多少 */
    DMA_DeInit(DMA1_Channel6);
    dma.DMA_PeripheralBaseAddr = (uint32_t)&USART2->DR;
    dma.DMA_MemoryBaseAddr     = (uint32_t)s_esp_rx;
    dma.DMA_DIR                = DMA_DIR_PeripheralSRC;
    dma.DMA_BufferSize         = ESP_RX_SIZE;
    dma.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
    dma.DMA_MemoryInc          = DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    dma.DMA_MemoryDataSize     = DMA_MemoryDataSize_Byte;
    dma.DMA_Mode               = DMA_Mode_Circular;
    dma.DMA_Priority           = DMA_Priority_High;
    dma.DMA_M2M                = DMA_M2M_Disable;
    DMA_Init(DMA1_Channel6, &dma);

    DMA_Cmd(DMA1_Channel6, ENABLE);
    USART_DMACmd(USART2, USART_DMAReq_Rx, ENABLE);
    USART_Cmd(USART2, ENABLE);
}

int hw_uart_set_baud(hw_uart_t u, uint32_t baud)
{
    if (u == HW_UART_DEBUG) {
        usart1_init(baud);
    } else {
        /* 改波特率时需要先停 DMA，避免半个字节被搬走 */
        USART_Cmd(USART2, DISABLE);
        DMA_Cmd(DMA1_Channel6, DISABLE);
        usart2_init(baud);
        s_esp_rd = 0;
    }
    return 0;
}

int hw_uart_write(hw_uart_t u, const uint8_t *p, uint32_t n)
{
    USART_TypeDef *us = (u == HW_UART_DEBUG) ? USART1 : USART2;
    uint32_t guard = n * 2000u + 10000u;

    while (n--) {
        while (USART_GetFlagStatus(us, USART_FLAG_TXE) == RESET) {
            if (--guard == 0u) {
                return -1;
            }
        }
        USART_SendData(us, *p++);
    }
    return 0;
}

int hw_uart_write_isr(hw_uart_t u, const uint8_t *p, uint32_t n)
{
    return hw_uart_write(u, p, n);
}

uint32_t hw_uart_avail(hw_uart_t u)
{
    if (u == HW_UART_DEBUG) {
        return (uint32_t)((s_dbg_rx_wr + DBG_RX_SIZE - s_dbg_rx_rd) % DBG_RX_SIZE);
    } else {
        uint16_t wr = (uint16_t)(ESP_RX_SIZE - DMA_GetCurrDataCounter(DMA1_Channel6));
        return (uint32_t)((wr + ESP_RX_SIZE - s_esp_rd) % ESP_RX_SIZE);
    }
}

uint32_t hw_uart_read(hw_uart_t u, uint8_t *p, uint32_t max)
{
    uint32_t got = 0;

    if (u == HW_UART_DEBUG) {
        while (got < max && s_dbg_rx_rd != s_dbg_rx_wr) {
            p[got++] = s_dbg_rx[s_dbg_rx_rd];
            s_dbg_rx_rd = (uint16_t)((s_dbg_rx_rd + 1u) % DBG_RX_SIZE);
        }
    } else {
        uint16_t cndtr = DMA_GetCurrDataCounter(DMA1_Channel6);
        uint16_t wr;

        /* 防御：CNDTR 读回 0（暂停/刚绕回的那一瞬）时 512-CNDTR = 512，
         * 而 s_esp_rd 只在 0~511 里转，条件 s_esp_rd != wr 永远成立，
         * 会把 while 变成死循环。把 512 归一到 0。 */
        if (cndtr > ESP_RX_SIZE) {
            cndtr = 0u;
        }
        wr = (uint16_t)((ESP_RX_SIZE - cndtr) % ESP_RX_SIZE);
        while (got < max && s_esp_rd != wr) {
            p[got++] = s_esp_rx[s_esp_rd];
            s_esp_rd = (uint16_t)((s_esp_rd + 1u) % ESP_RX_SIZE);
        }
    }
    return got;
}

void hw_uart_flush_rx(hw_uart_t u)
{
    if (u == HW_UART_DEBUG) {
        s_dbg_rx_rd = s_dbg_rx_wr;
    } else {
        uint16_t cndtr = DMA_GetCurrDataCounter(DMA1_Channel6);
        if (cndtr > ESP_RX_SIZE) {
            cndtr = 0u;
        }
        s_esp_rd = (uint16_t)((ESP_RX_SIZE - cndtr) % ESP_RX_SIZE);
    }
}

/* ============================================================ 硬件 I2C1 */
static void i2c_gpio_init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    gpio.GPIO_Pin   = GPIO_Pin_6 | GPIO_Pin_7;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_OD;
    GPIO_Init(GPIOB, &gpio);
}

static void i2c_hw_init(void)
{
    I2C_InitTypeDef i2c;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1, ENABLE);
    i2c_gpio_init();

    I2C_DeInit(I2C1);
    i2c.I2C_Mode                = I2C_Mode_I2C;
    i2c.I2C_DutyCycle           = I2C_DutyCycle_2;
    i2c.I2C_OwnAddress1         = 0x00;
    i2c.I2C_Ack                 = I2C_Ack_Enable;
    i2c.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
    i2c.I2C_ClockSpeed          = FM_I2C_SPEED_HZ;
    I2C_Init(I2C1, &i2c);
    I2C_Cmd(I2C1, ENABLE);
}

static int i2c_wait(uint32_t flag, int set, uint32_t us)
{
    uint32_t loops = TIMEOUT_LOOP(us);
    while (loops--) {
        FlagStatus st = I2C_GetFlagStatus(I2C1, flag);
        if ((set && st != RESET) || (!set && st == RESET)) {
            return 0;
        }
    }
    return -1;
}

static int i2c_start(uint8_t addr7, int read)
{
    if (i2c_wait(I2C_FLAG_BUSY, 0, 5000) != 0) {
        return -1;
    }
    I2C_GenerateSTART(I2C1, ENABLE);
    if (i2c_wait(I2C_FLAG_SB, 1, 5000) != 0) {
        return -1;
    }
    I2C_Send7bitAddress(I2C1, (uint8_t)(addr7 << 1),
                        read ? I2C_Direction_Receiver : I2C_Direction_Transmitter);
    if (i2c_wait(I2C_FLAG_ADDR, 1, 5000) != 0) {
        /* 无应答：补一个 STOP，否则总线会一直挂着 */
        I2C_GenerateSTOP(I2C1, ENABLE);
        return -2;
    }
    (void)I2C_ReadRegister(I2C1, I2C_Register_SR1);   /* 清 ADDR */
    (void)I2C_ReadRegister(I2C1, I2C_Register_SR2);
    return 0;
}

int hw_i2c_write(uint8_t addr7, const uint8_t *p, uint16_t n)
{
    int rc = i2c_start(addr7, 0);
    if (rc != 0) {
        return rc;
    }
    while (n--) {
        if (i2c_wait(I2C_FLAG_TXE, 1, 5000) != 0) {
            I2C_GenerateSTOP(I2C1, ENABLE);
            return -3;
        }
        I2C_SendData(I2C1, *p++);
    }
    if (i2c_wait(I2C_FLAG_BTF, 1, 5000) != 0) {
        I2C_GenerateSTOP(I2C1, ENABLE);
        return -4;
    }
    I2C_GenerateSTOP(I2C1, ENABLE);
    return 0;
}

int hw_i2c_read(uint8_t addr7, uint8_t *p, uint16_t n)
{
    int rc = i2c_start(addr7, 1);
    if (rc != 0) {
        return rc;
    }
    if (n == 0u) {
        I2C_GenerateSTOP(I2C1, ENABLE);
        return 0;
    }
    while (n) {
        if (n == 1u) {
            I2C_AcknowledgeConfig(I2C1, DISABLE);
            I2C_GenerateSTOP(I2C1, ENABLE);
        }
        if (i2c_wait(I2C_FLAG_RXNE, 1, 5000) != 0) {
            I2C_AcknowledgeConfig(I2C1, ENABLE);
            return -3;
        }
        *p++ = I2C_ReceiveData(I2C1);
        n--;
    }
    I2C_AcknowledgeConfig(I2C1, ENABLE);
    return 0;
}

int hw_i2c_write_read(uint8_t addr7, const uint8_t *w, uint16_t wn,
                      uint8_t *r, uint16_t rn)
{
    int rc = hw_i2c_write(addr7, w, wn);
    if (rc != 0) {
        return rc;
    }
    return hw_i2c_read(addr7, r, rn);
}

int hw_i2c_probe(uint8_t addr7)
{
    int rc = i2c_start(addr7, 0);
    if (rc == 0) {
        I2C_GenerateSTOP(I2C1, ENABLE);
    }
    return rc;
}

void hw_i2c_recover(void)
{
    GPIO_InitTypeDef gpio;
    int i;

    I2C_Cmd(I2C1, DISABLE);
    I2C_DeInit(I2C1);

    /* 把两根线改成开漏输出，手动打 9 个时钟把从机的半截字节挤出去 */
    gpio.GPIO_Pin   = GPIO_Pin_6 | GPIO_Pin_7;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_Out_OD;
    GPIO_Init(GPIOB, &gpio);
    GPIO_SetBits(GPIOB, GPIO_Pin_6 | GPIO_Pin_7);
    hw_delay_us(10);

    for (i = 0; i < 9; i++) {
        GPIO_ResetBits(GPIOB, GPIO_Pin_6);
        hw_delay_us(5);
        GPIO_SetBits(GPIOB, GPIO_Pin_6);
        hw_delay_us(5);
    }
    /* 手动 STOP：SDA 低 → SCL 高 → SDA 高 */
    GPIO_ResetBits(GPIOB, GPIO_Pin_7);
    hw_delay_us(5);
    GPIO_SetBits(GPIOB, GPIO_Pin_6);
    hw_delay_us(5);
    GPIO_SetBits(GPIOB, GPIO_Pin_7);
    hw_delay_us(5);

    i2c_hw_init();
}

/* ============================================================ 软件 I2C（OLED） */
static void swi2c_delay(void)
{
    /* 3us → 5us：杜邦线长、上拉偏弱时 3us 的上升沿时间不够，OLED 会
     * 间歇性 NACK（日志表现为 flush page N failed，然后又 init ok）。
     * 说明书的故障对照里也写了：花屏/读写不稳定 → 把 3us 改 5us。 */
    hw_delay_us(5);
}

void hw_swi2c_init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    gpio.GPIO_Pin   = (uint16_t)((1u << FM_PIN_OLED_SCL) | (1u << FM_PIN_OLED_SDA));
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_Out_OD;
    GPIO_Init(GPIOB, &gpio);
    GPIO_SetBits(GPIOB, (uint16_t)((1u << FM_PIN_OLED_SCL) | (1u << FM_PIN_OLED_SDA)));
}

static void swi2c_start(void)
{
    GPIO_SetBits(GPIOB, (uint16_t)((1u << FM_PIN_OLED_SDA) | (1u << FM_PIN_OLED_SCL)));
    swi2c_delay();
    GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    swi2c_delay();
    GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
    swi2c_delay();
}

static void swi2c_stop(void)
{
    GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    swi2c_delay();
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
    swi2c_delay();
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    swi2c_delay();
}

static int swi2c_write_byte(uint8_t b)
{
    int i, ack;
    for (i = 0; i < 8; i++) {
        if (b & 0x80u) {
            GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
        } else {
            GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
        }
        swi2c_delay();
        GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
        swi2c_delay();
        GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
        swi2c_delay();
        b = (uint8_t)(b << 1);
    }
    /* 第 9 个时钟读 ACK */
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    swi2c_delay();
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
    swi2c_delay();
    ack = (GPIO_ReadInputDataBit(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA)) == Bit_RESET) ? 0 : -1;
    GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
    swi2c_delay();
    return ack;
}

/* 总线被从机拉死/传输中途 NACK 时的恢复：释放 SDA，打 9 个 SCL 把从机
 * 里没发完的字节挤出去，再补一个 STOP。和硬件 I2C1 的 hw_i2c_recover 思路一致。 */
static void swi2c_bus_reset(void)
{
    uint8_t i;

    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    for (i = 0u; i < 9u; i++) {
        GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
        swi2c_delay();
        GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
        swi2c_delay();
    }
    GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    swi2c_delay();
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SCL));
    swi2c_delay();
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_OLED_SDA));
    swi2c_delay();
}

static int swi2c_send(uint8_t addr7, uint8_t ctrl, const uint8_t *p, uint16_t n)
{
    swi2c_start();
    if (swi2c_write_byte((uint8_t)(addr7 << 1)) != 0) {
        swi2c_stop();
        swi2c_bus_reset();
        return -1;
    }
    if (swi2c_write_byte(ctrl) != 0) {
        swi2c_stop();
        swi2c_bus_reset();
        return -2;
    }
    while (n--) {
        if (swi2c_write_byte(*p++) != 0) {
            swi2c_stop();
            swi2c_bus_reset();
            return -3;
        }
    }
    swi2c_stop();
    return 0;
}

int hw_swi2c_write(uint8_t addr7, const uint8_t *p, uint16_t n)
{
    return swi2c_send(addr7, 0x40, p, n);   /* 0x40 = 数据 */
}

int hw_swi2c_write_cmd(uint8_t addr7, const uint8_t *p, uint16_t n)
{
    return swi2c_send(addr7, 0x00, p, n);   /* 0x00 = 命令 */
}

void hw_swi2c_levels(uint8_t *scl_hi, uint8_t *sda_hi)
{
    if (scl_hi) {
        *scl_hi = (GPIO_ReadInputDataBit(GPIOB,
                      (uint16_t)(1u << FM_PIN_OLED_SCL)) == Bit_SET) ? 1u : 0u;
    }
    if (sda_hi) {
        *sda_hi = (GPIO_ReadInputDataBit(GPIOB,
                      (uint16_t)(1u << FM_PIN_OLED_SDA)) == Bit_SET) ? 1u : 0u;
    }
}

/* ============================================================ SPI1（SD 卡） */
int hw_spi_init(void)
{
    GPIO_InitTypeDef gpio;
    SPI_InitTypeDef  spi;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_SPI1, ENABLE);

    gpio.GPIO_Pin   = GPIO_Pin_5 | GPIO_Pin_7;      /* SCK / MOSI */
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin  = GPIO_Pin_6;                    /* MISO */
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin   = GPIO_Pin_4;                   /* CS 软件控制 */
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetBits(GPIOA, GPIO_Pin_4);

    SPI_I2S_DeInit(SPI1);
    spi.SPI_Direction         = SPI_Direction_2Lines_FullDuplex;
    spi.SPI_Mode              = SPI_Mode_Master;
    spi.SPI_DataSize          = SPI_DataSize_8b;
    spi.SPI_CPOL              = SPI_CPOL_Low;
    spi.SPI_CPHA              = SPI_CPHA_1Edge;
    spi.SPI_NSS               = SPI_NSS_Soft;
    spi.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_8;   /* 72/8 = 9 MHz */
    spi.SPI_FirstBit          = SPI_FirstBit_MSB;
    spi.SPI_CRCPolynomial     = 7;
    SPI_Init(SPI1, &spi);
    SPI_Cmd(SPI1, ENABLE);
    return 0;
}

void hw_spi_slow(int on)
{
    /* SD 卡初始化阶段（CMD0/CMD8/ACMD41）要求 SCK ≤ 400kHz。
     * 改 BR 之前必须先关掉 SPE，否则分频不会生效。 */
    uint16_t br = (uint16_t)(on ? SPI_BaudRatePrescaler_256
                                : SPI_BaudRatePrescaler_8);

    SPI1->CR1 &= (uint16_t)~0x0040u;
    SPI1->CR1 &= (uint16_t)~0x0038u;        /* 清 BR[2:0] */
    SPI1->CR1 |= (uint16_t)(br & 0x0038u);
    SPI1->CR1 |= 0x0040u;
}

int hw_spi_xfer(const uint8_t *tx, uint8_t *rx, uint16_t n)
{
    uint32_t guard;

    while (n--) {
        guard = 100000u;
        while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET) {
            if (--guard == 0u) {
                return -1;
            }
        }
        SPI_I2S_SendData(SPI1, tx ? *tx++ : 0xFFu);

        guard = 100000u;
        while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) == RESET) {
            if (--guard == 0u) {
                return -1;
            }
        }
        {
            uint16_t v = SPI_I2S_ReceiveData(SPI1);
            if (rx) {
                *rx++ = (uint8_t)v;
            }
        }
    }
    return 0;
}

void hw_spi_cs(int level)
{
    if (level) {
        GPIO_ResetBits(GPIOA, GPIO_Pin_4);
    } else {
        GPIO_SetBits(GPIOA, GPIO_Pin_4);
    }
}

/* ============================================================ ADC 音频 */
/** 音频采集：关掉时整段不参与编译（连 1.25KB 缓冲都不占） */
#if FM_ENABLE_AUDIO
int hw_adc_start(hw_adc_cb_t cb, void *user)
{
    GPIO_InitTypeDef gpio;
    ADC_InitTypeDef  adc;
    TIM_TimeBaseInitTypeDef tb;
    TIM_OCInitTypeDef       oc;
    DMA_InitTypeDef         dma;
    NVIC_InitTypeDef        nvic;

    if (s_adc_running) {
        return -1;
    }
    s_adc_cb   = cb;
    s_adc_user = user;
    s_adc_running = 1;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);

    gpio.GPIO_Pin  = GPIO_Pin_1;                    /* PA1 = ADC1_IN1 */
    gpio.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOA, &gpio);

    /* TIM2: 72MHz/(72) = 1MHz 计数，周期 124 → 8kHz 更新 */
    tb.TIM_Prescaler     = 72u - 1u;
    tb.TIM_CounterMode   = TIM_CounterMode_Up;
    tb.TIM_Period        = (uint16_t)((1000000u / FM_ADC_SAMPLE_HZ) - 1u);
    tb.TIM_ClockDivision = TIM_CKD_DIV1;
    tb.TIM_RepetitionCounter = 0;
    TIM_TimeBaseInit(TIM2, &tb);

    oc.TIM_OCMode      = TIM_OCMode_PWM1;
    oc.TIM_OutputState = TIM_OutputState_Enable;
    oc.TIM_Pulse       = (uint16_t)(tb.TIM_Period / 2u);
    oc.TIM_OCPolarity  = TIM_OCPolarity_High;
    TIM_OC2Init(TIM2, &oc);
    TIM_CtrlPWMOutputs(TIM2, ENABLE);
    TIM_Cmd(TIM2, ENABLE);

    dma.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->DR;
    dma.DMA_MemoryBaseAddr     = (uint32_t)s_adc_raw;
    dma.DMA_DIR                = DMA_DIR_PeripheralSRC;
    dma.DMA_BufferSize         = (uint32_t)(AUDIO_DMA_CHUNK * 2u);
    dma.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
    dma.DMA_MemoryInc          = DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    dma.DMA_MemoryDataSize     = DMA_MemoryDataSize_HalfWord;
    dma.DMA_Mode               = DMA_Mode_Circular;
    dma.DMA_Priority           = DMA_Priority_VeryHigh;
    dma.DMA_M2M                = DMA_M2M_Disable;
    DMA_DeInit(DMA1_Channel1);
    DMA_Init(DMA1_Channel1, &dma);
    DMA_ITConfig(DMA1_Channel1, DMA_IT_HT | DMA_IT_TC, ENABLE);

    adc.ADC_Mode               = ADC_Mode_Independent;
    adc.ADC_ScanConvMode       = DISABLE;
    adc.ADC_ContinuousConvMode = DISABLE;
    adc.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_T2_CC2;
    adc.ADC_DataAlign          = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &adc);
    ADC_RegularChannelConfig(ADC1, ADC_Channel_1, 1, ADC_SampleTime_55Cycles5);
    ADC_DMACmd(ADC1, ENABLE);
    ADC_ExternalTrigConvCmd(ADC1, ENABLE);
    ADC_Cmd(ADC1, ENABLE);

    /* ADC 校准 */
    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1) == SET) { }
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1) == SET) { }

    nvic.NVIC_IRQChannel                   = DMA1_Channel1_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 5u;
    nvic.NVIC_IRQChannelSubPriority        = 0u;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    DMA_Cmd(DMA1_Channel1, ENABLE);
    return 0;
}

void hw_adc_stop(void)
{
    if (!s_adc_running) {
        return;
    }
    s_adc_running = 0;
    TIM_Cmd(TIM2, DISABLE);
    ADC_ExternalTrigConvCmd(ADC1, DISABLE);
    DMA_Cmd(DMA1_Channel1, DISABLE);
    ADC_Cmd(ADC1, DISABLE);
}

void DMA1_Channel1_IRQHandler(void)
{
    uint32_t flags = DMA1->ISR;
    const uint16_t *src;

    if (flags & DMA1_IT_HT1) {
        DMA1->IFCR = DMA1_IT_HT1;
        src = &s_adc_raw[0];
    } else if (flags & DMA1_IT_TC1) {
        DMA1->IFCR = DMA1_IT_TC1;
        src = &s_adc_raw[AUDIO_DMA_CHUNK];
    } else {
        return;
    }

    if (!s_adc_running || s_adc_cb == NULL) {
        return;
    }
    /* 12 位压 8 位；这里只做搬运，不做任何处理 */
    for (uint32_t i = 0; i < AUDIO_DMA_CHUNK; i++) {
        s_adc_out[i] = (uint8_t)(src[i] >> 4);
    }
    s_adc_cb(s_adc_out, AUDIO_DMA_CHUNK, s_adc_user);
}
#endif /* FM_ENABLE_AUDIO */

/* ============================================================ 内部 Flash */
int hw_flash_erase_page(uint32_t addr)
{
    if (addr < FM_FLASH_DATA_BASE || addr >= 0x08010000u) {
        return -1;
    }
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    if (FLASH_ErasePage(addr) != FLASH_COMPLETE) {
        FLASH_Lock();
        return -2;
    }
    FLASH_Lock();
    return 0;
}

int hw_flash_write(uint32_t addr, const void *p, uint32_t n)
{
    const uint8_t *src = (const uint8_t *)p;
    int rc = 0;

    if (addr < FM_FLASH_DATA_BASE || (addr + n) > 0x08010000u) {
        return -1;
    }
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);

    while (n >= 2u) {
        uint16_t hw = (uint16_t)(src[0] | ((uint16_t)src[1] << 8));
        if (FLASH_ProgramHalfWord(addr, hw) != FLASH_COMPLETE) {
            rc = -2;
            break;
        }
        addr += 2u;
        src  += 2u;
        n    -= 2u;
    }
    if (rc == 0 && n == 1u) {
        uint16_t hw = (uint16_t)(src[0] | 0xFF00u);
        if (FLASH_ProgramHalfWord(addr, hw) != FLASH_COMPLETE) {
            rc = -2;
        }
    }
    FLASH_Lock();
    return rc;
}

void hw_flash_read(uint32_t addr, void *p, uint32_t n)
{
    memcpy(p, (const void *)addr, n);
}

/* ============================================================ 看门狗 */
void hw_wdg_init(uint32_t timeout_ms)
{
    /* LSI ≈ 40kHz，预分频 64 → 每计数 1.6ms（625Hz）
     * 要 timeout_ms 毫秒 → 计数 = timeout_ms / 1.6 = timeout_ms * 5 / 8 */
    uint32_t reload = (timeout_ms * 5u) / 8u;
    if (reload > 0xFFFu) {
        reload = 0xFFFu;
    }
    if (reload < 10u) {
        reload = 10u;
    }
    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);
    IWDG_SetPrescaler(IWDG_Prescaler_64);
    IWDG_SetReload((uint16_t)reload);
    IWDG_ReloadCounter();
    IWDG_Enable();
}

void hw_wdg_feed(void)
{
    IWDG_ReloadCounter();
}

uint32_t hw_wdg_reset_cause(void)
{
    uint32_t cause = 0;
    if (RCC_GetFlagStatus(RCC_FLAG_IWDGRST) != RESET) {
        cause |= 1u;
    }
    if (RCC_GetFlagStatus(RCC_FLAG_PORRST) != RESET) {
        cause |= 2u;
    }
    if (RCC_GetFlagStatus(RCC_FLAG_SFTRST) != RESET) {
        cause |= 4u;
    }
    RCC_ClearFlag();
    return cause;
}

/* ============================================================ LED / 初始化 */
static void led_init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOB, ENABLE);

    gpio.GPIO_Pin   = (uint16_t)(1u << FM_PIN_LED_RUN);
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOC, &gpio);
    GPIO_SetBits(GPIOC, (uint16_t)(1u << FM_PIN_LED_RUN));   /* 灭（低有效） */

    gpio.GPIO_Pin = (uint16_t)(1u << FM_PIN_LED_ALARM);
    GPIO_Init(GPIOB, &gpio);
    GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_LED_ALARM));
}

void hw_led_run(int on)
{
    if (on) {
        GPIO_ResetBits(GPIOC, (uint16_t)(1u << FM_PIN_LED_RUN));
    } else {
        GPIO_SetBits(GPIOC, (uint16_t)(1u << FM_PIN_LED_RUN));
    }
}

void hw_led_alarm(int on)
{
    if (on) {
        GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_LED_ALARM));
    } else {
        GPIO_ResetBits(GPIOB, (uint16_t)(1u << FM_PIN_LED_ALARM));
    }
}

static void key_gpio_init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    gpio.GPIO_Pin   = (uint16_t)((1u << FM_PIN_KEY1) | (1u << FM_PIN_KEY2));
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    gpio.GPIO_Mode  = GPIO_Mode_IPU;        /* 内部上拉：松开读 1 */
    GPIO_Init(GPIOB, &gpio);
}

uint8_t hw_key_read(void)
{
    uint8_t m = 0u;
    if (GPIO_ReadInputDataBit(GPIOB, (uint16_t)(1u << FM_PIN_KEY1)) != Bit_RESET) {
        m |= 1u;
    }
    if (GPIO_ReadInputDataBit(GPIOB, (uint16_t)(1u << FM_PIN_KEY2)) != Bit_RESET) {
        m |= 2u;
    }
    return m;
}

static void esp_ctrl_init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    gpio.GPIO_Pin   = (uint16_t)((1u << FM_PIN_ESP_RST) | (1u << FM_PIN_ESP_CHPD));
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOB, &gpio);
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_ESP_CHPD));  /* 使能 */
    GPIO_SetBits(GPIOB, (uint16_t)(1u << FM_PIN_ESP_RST));   /* 释放复位 */
}

void hw_clock_info(uint32_t *sysclk_hz)
{
    if (sysclk_hz) {
        *sysclk_hz = s_sysclk;
    }
}

int hw_init(void)
{
    NVIC_InitTypeDef nvic;

    SystemCoreClockUpdate();
    s_sysclk = SystemCoreClock;

    /* 4 位抢占优先级，与 FreeRTOSConfig 里的 configPRIO_BITS 对应 */
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    /* DWT 周期计数器，用于微秒级延时与耗时测量 */
    HW_DEMCR |= (1u << 24);
    HW_DWT_CYCCNT = 0;
    HW_DWT_CTRL  |= (1u << 0);

    led_init();
    key_gpio_init();
    esp_ctrl_init();
    uart_gpio_init();
    usart1_init(FM_DEBUG_BAUD);
    usart2_init(FM_ESP_BAUD);
    i2c_hw_init();
    hw_swi2c_init();
    (void)hw_spi_init();

    /* USART1 RX 中断优先级必须 ≥ configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY */
    nvic.NVIC_IRQChannel                   = USART1_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 6u;
    nvic.NVIC_IRQChannelSubPriority        = 0u;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    return 0;
}

/* ============================================================ 中断入口 */
void USART1_IRQHandler(void)
{
    if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET) {
        uint8_t c = (uint8_t)(USART_ReceiveData(USART1) & 0xFFu);
        dbg_rx_push(c);
        USART_ClearITPendingBit(USART1, USART_IT_RXNE);
    }
    if (USART_GetFlagStatus(USART1, USART_FLAG_ORE) != RESET) {
        (void)USART_ReceiveData(USART1);        /* 清溢出 */
    }
}
