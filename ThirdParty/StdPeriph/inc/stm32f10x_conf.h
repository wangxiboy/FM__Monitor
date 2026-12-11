/*
 * stm32f10x_conf.h —— 标准外设库裁剪配置
 * ============================================================================
 * 只包含本项目真正用到的模块；没列出的模块不参与编译，省 Flash。
 * 新增外设（比如以后要用 RTC）时，取消对应注释并把它加进 Makefile 的源文件列表。
 * ============================================================================
 */
#ifndef STM32F10X_CONF_H
#define STM32F10X_CONF_H

#include "stm32f10x_adc.h"
#include "stm32f10x_dma.h"
#include "stm32f10x_flash.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_i2c.h"
#include "stm32f10x_iwdg.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_spi.h"
#include "stm32f10x_tim.h"
#include "stm32f10x_usart.h"
#include "misc.h"

/* 断言：调试版可以打开 USE_FULL_ASSERT，运行时定位参数错误 */
/* #define USE_FULL_ASSERT    1 */

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line);
#define assert_param(expr) ((expr) ? (void)0 : assert_failed((uint8_t *)__FILE__, __LINE__))
#else
#define assert_param(expr) ((void)0)
#endif

#endif /* STM32F10X_CONF_H */
