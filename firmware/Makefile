# MasterCar —— arm-none-eabi-gcc 构建（供 CI / 无 Keil 环境使用）
# 用法：make          生成 build/MasterCar.elf / .hex / .bin
#       make clean

TARGET    := MasterCar
BUILD     := build
PREFIX    ?= arm-none-eabi-
CC        := $(PREFIX)gcc
AS        := $(PREFIX)gcc -x assembler-with-cpp
CP        := $(PREFIX)objcopy
SZ        := $(PREFIX)size

CPU       := -mcpu=cortex-m3 -mthumb
DEFS      := -DUSE_HAL_DRIVER -DSTM32F103xB
INCS      := -ICore/Inc \
             -IDrivers/CMSIS/Include \
             -IDrivers/CMSIS/Device/ST/STM32F1xx/Include \
             -IDrivers/STM32F1xx_HAL_Driver/Inc

CFLAGS    := $(CPU) $(DEFS) $(INCS) -O2 -g3 -Wall -Wextra \
             -ffunction-sections -fdata-sections -fno-common

LDSCRIPT  := gcc/STM32F103XB_FLASH.ld
LDFLAGS   := $(CPU) -T$(LDSCRIPT) --specs=nano.specs --specs=nosys.specs \
             -Wl,-Map=$(BUILD)/$(TARGET).map,--cref -Wl,--gc-sections -Wl,--print-memory-usage

# ---- 源文件 ----
C_SOURCES := $(wildcard Core/Src/*.c) \
             $(filter-out %_template.c,$(wildcard Drivers/STM32F1xx_HAL_Driver/Src/*.c))

ASM_SOURCES := gcc/startup_stm32f103xb.s

OBJECTS := $(addprefix $(BUILD)/,$(notdir $(C_SOURCES:.c=.o)))
vpath %.c $(sort $(dir $(C_SOURCES)))

OBJECTS += $(addprefix $(BUILD)/,$(notdir $(ASM_SOURCES:.s=.o)))
vpath %.s $(sort $(dir $(ASM_SOURCES)))

# ---- 目标 ----
.PHONY: all clean

all: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).hex $(BUILD)/$(TARGET).bin

$(BUILD)/%.o: %.c Makefile | $(BUILD)
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD)/%.o: %.s Makefile | $(BUILD)
	$(AS) -c $(CPU) $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJECTS) Makefile
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(SZ) $@

$(BUILD)/%.hex: $(BUILD)/%.elf | $(BUILD)
	$(CP) -O ihex $< $@

$(BUILD)/%.bin: $(BUILD)/%.elf | $(BUILD)
	$(CP) -O binary -S $< $@

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)
