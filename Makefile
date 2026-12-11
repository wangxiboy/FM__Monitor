# ==============================================================================
#  FM_Monitor —— STM32F103C8T6 FM 黑电台监测节点
#  GCC 构建（arm-none-eabi-gcc），与 Keil 工程互不干扰、源文件完全相同
#
#    make            编译，输出 Build/FM_Monitor.hex / .bin / .elf
#    make clean      清理
#    make size       查看 Flash / RAM 占用
#
#  需要 arm-none-eabi-gcc 在 PATH 中；若不在，用 PREFIX 指定绝对路径：
#    make PREFIX="C:/path/to/bin/arm-none-eabi-"
# ==============================================================================
PREFIX  ?= arm-none-eabi-
CC      := $(PREFIX)gcc
AS      := $(PREFIX)gcc -x assembler-with-cpp
OBJCOPY := $(PREFIX)objcopy
SIZE    := $(PREFIX)size

TARGET   := FM_Monitor
BUILD    := Build

# ---- 芯片与优化 -------------------------------------------------------------
CPU      := -mcpu=cortex-m3
MCU      := $(CPU) -mthumb -mfloat-abi=soft
OPT      := -O1
DEBUG    := -g3 -gdwarf-2

# ---- 宏 ---------------------------------------------------------------------
C_DEFS   := -DUSE_STDPERIPH_DRIVER -DSTM32F10X_MD -DHSE_VALUE=8000000

# ---- 头文件路径 -------------------------------------------------------------
C_INCS   := -ICore/Inc -IPort -IBSP -IMID \
            -IThirdParty/CMSIS \
            -IThirdParty/StdPeriph/inc \
            -IThirdParty/FreeRTOS/include \
            -IThirdParty/FreeRTOS/portable/ARM_CM3

CFLAGS   := $(MCU) $(C_DEFS) $(C_INCS) $(OPT) $(DEBUG) \
            -std=gnu11 -Wall -Wno-unused-parameter \
            -ffunction-sections -fdata-sections -fno-common

ASFLAGS  := $(MCU) $(OPT) $(DEBUG) -Wall

LDSCRIPT := STM32F103C8Tx_FLASH.ld
LDFLAGS  := $(MCU) -T$(LDSCRIPT) -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map \
            -Wl,--print-memory-usage

# ---- 源文件 -----------------------------------------------------------------
C_SOURCES := \
  $(wildcard Core/Src/*.c) \
  $(wildcard Port/*.c) \
  $(wildcard BSP/*.c) \
  $(wildcard MID/*.c) \
  ThirdParty/CMSIS/system_stm32f10x.c \
  $(wildcard ThirdParty/StdPeriph/src/*.c) \
  ThirdParty/FreeRTOS/tasks.c \
  ThirdParty/FreeRTOS/queue.c \
  ThirdParty/FreeRTOS/list.c \
  ThirdParty/FreeRTOS/timers.c \
  ThirdParty/FreeRTOS/event_groups.c \
  ThirdParty/FreeRTOS/stream_buffer.c \
  ThirdParty/FreeRTOS/portable/ARM_CM3/port.c \
  ThirdParty/FreeRTOS/portable/MemMang/heap_4.c

ASM_SOURCES := ThirdParty/CMSIS/startup_gcc/startup_stm32f10x_md.s

OBJECTS := $(addprefix $(BUILD)/,$(notdir $(C_SOURCES:.c=.o)))
vpath %.c $(sort $(dir $(C_SOURCES)))
OBJECTS += $(addprefix $(BUILD)/,$(notdir $(ASM_SOURCES:.s=.o)))
vpath %.s $(sort $(dir $(ASM_SOURCES)))

# ---- 规则 -------------------------------------------------------------------
all: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).hex $(BUILD)/$(TARGET).bin

$(BUILD)/%.o: %.c | $(BUILD)
	@echo "  CC   $<"
	@$(CC) -c $(CFLAGS) $< -o $@

$(BUILD)/%.o: %.s | $(BUILD)
	@echo "  AS   $<"
	@$(AS) -c $(ASFLAGS) $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJECTS) $(LDSCRIPT) | $(BUILD)
	@echo "  LD   $@"
	@$(CC) $(OBJECTS) $(LDFLAGS) -o $@

$(BUILD)/%.hex: $(BUILD)/%.elf
	@echo "  HEX  $@"
	@$(OBJCOPY) -O ihex $< $@

$(BUILD)/%.bin: $(BUILD)/%.elf
	@echo "  BIN  $@"
	@$(OBJCOPY) -O binary -S $< $@

# 目录操作用 cmd 语法：Windows 下 GNU make 直接调 cmd，不经过 shell
$(BUILD):
	@if not exist $(BUILD) mkdir $(BUILD)

size: $(BUILD)/$(TARGET).elf
	@$(SIZE) $<

clean:
	@if exist $(BUILD) rmdir /s /q $(BUILD)

.PHONY: all clean size
