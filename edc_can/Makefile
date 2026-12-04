##############################################################################
# 罐端 edc_can —— arm-none-eabi-gcc 构建
#
# 为什么需要这份 Makefile：
#   原工程是 Keil（uVision）工程，本机 Keil 只装了 C51，没有 ARM 编译器，
#   所以 F7 一定失败。D:\stm32 里有一套 arm-none-eabi-gcc 13.3 + openocd，
#   这份 Makefile 让同一套源码用 GCC 直接编出 .elf/.hex。
#
# 用法（在 Git Bash 里）：
#   /d/stm32/tools/toolchain/mingw64/bin/make.exe
#   /d/stm32/tools/toolchain/mingw64/bin/make.exe flash
##############################################################################

TARGET  := MasterCar
BUILD   := build

# 工具链在 PATH 里（调用时加 PATH=/d/stm32/tools/toolchain/mingw64/bin:$PATH）
CC      := arm-none-eabi-gcc
CXX     := arm-none-eabi-g++
CP      := arm-none-eabi-objcopy
SZ      := arm-none-eabi-size
OCD     := openocd
OCD_CFG := openocd.cfg

HAL_DIR   := Drivers/STM32F1xx_HAL_Driver
CMSIS_DEV := Drivers/CMSIS/Device/ST/STM32F1xx
CMSIS_INC := Drivers/CMSIS/Include

INCLUDES := \
-I Core/Inc \
-I $(HAL_DIR)/Inc \
-I $(HAL_DIR)/Inc/Legacy \
-I $(CMSIS_DEV)/Include \
-I $(CMSIS_INC)

DEFS := -DUSE_HAL_DRIVER -DSTM32F103xB

C_SOURCES   := $(wildcard Core/Src/*.c) $(wildcard $(HAL_DIR)/Src/*.c)
C_SOURCES   := $(filter-out %_template.c,$(C_SOURCES))
CPP_SOURCES := $(wildcard Core/Src/*.cpp)
ASM_SOURCES := $(wildcard Startup/*.s)

VPATH := Core/Src:$(HAL_DIR)/Src:Startup

CPU  := -mcpu=cortex-m3 -mthumb
OPT  := -O1 -g3
WARN := -Wall

CFLAGS   := $(CPU) $(OPT) $(WARN) $(DEFS) $(INCLUDES) -ffunction-sections -fdata-sections
CXXFLAGS := $(CFLAGS) -std=gnu++14 -fno-exceptions -fno-rtti -fno-threadsafe-statics
ASFLAGS  := $(CPU) -g3

LDFLAGS := $(CPU) \
  -T STM32F103C8TX_FLASH.ld \
  --specs=nano.specs --specs=nosys.specs \
  -Wl,--gc-sections \
  -Wl,-Map=$(BUILD)/$(TARGET).map \
  -Wl,--print-memory-usage

OBJECTS := $(addprefix $(BUILD)/,$(notdir $(C_SOURCES:.c=.o)))
OBJECTS += $(addprefix $(BUILD)/,$(notdir $(CPP_SOURCES:.cpp=.o)))
OBJECTS += $(addprefix $(BUILD)/,$(notdir $(ASM_SOURCES:.s=.o)))

SHELL := cmd.exe

.PHONY: all clean flash probe

all: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).bin $(BUILD)/$(TARGET).hex
	@echo.
	@echo [DONE] $(BUILD)/$(TARGET).elf  .bin  .hex

$(BUILD)/$(TARGET).elf: $(OBJECTS)
	$(CXX) $(OBJECTS) $(LDFLAGS) -o $@
	$(SZ) $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(CP) -O binary $< $@

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).elf
	$(CP) -O ihex $< $@

$(BUILD)/%.o: %.c | $(BUILD)
	@echo [CC] $<
	@$(CC) -c $(CFLAGS) $< -o $@

$(BUILD)/%.o: %.cpp | $(BUILD)
	@echo [CXX] $<
	@$(CXX) -c $(CXXFLAGS) $< -o $@

$(BUILD)/%.o: %.s | $(BUILD)
	@echo [AS] $<
	@$(CC) -x assembler-with-cpp -c $(ASFLAGS) $< -o $@

$(BUILD):
	@if not exist $(BUILD) mkdir $(BUILD)

# ---------- 烧录 ----------
probe:
	$(OCD) -f $(OCD_CFG) -c "init; flash probe 0; shutdown"

flash: $(BUILD)/$(TARGET).elf
	@echo [FLASH] programming $(TARGET).elf ...
	$(OCD) -f $(OCD_CFG) -c "init; halt; flash write_image erase $(BUILD)/$(TARGET).elf; verify_image $(BUILD)/$(TARGET).elf; shutdown"

clean:
	@if exist $(BUILD) rmdir /s /q $(BUILD)
	@echo [CLEAN] done
