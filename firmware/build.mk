TARGET := firmware
BUILD_DIR := build
OPT ?= -Os
LTO ?= -flto
V ?= 0
Q := $(if $(filter 1,$(V)),,@)
PREFIX := arm-none-eabi-
CC := $(PREFIX)gcc
AS := $(PREFIX)gcc -x assembler-with-cpp
CP := $(PREFIX)objcopy
SZ := $(PREFIX)size

MCU := -mcpu=cortex-m0plus -mthumb
DEFS := -DUSE_HAL_DRIVER -DSTM32C031xx

RTOS := Middlewares/FreeRTOS

VENDOR_INC := \
  -isystem Drivers/STM32C0xx_HAL_Driver/Inc \
  -isystem Drivers/STM32C0xx_HAL_Driver/Inc/Legacy \
  -isystem Drivers/CMSIS/Device/ST/STM32C0xx/Include \
  -isystem Drivers/CMSIS/Include \
  -isystem $(RTOS)/include \
  -isystem $(RTOS)/portable/GCC/ARM_CM0

OWN_INC := \
  -ICore/Inc \
  -IInterfaces/Inc \
  -IDevices/Inc \
  -IPlatform/Inc \
  -IApp/Inc \
  -IOs/Inc

HAL_MODULES ?= hal hal_cortex

VENDOR_SRC := \
  $(foreach m,$(HAL_MODULES),Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_$(m).c) \
  Core/Src/system_stm32c0xx.c \
  Core/Src/sysmem.c \
  Core/Src/syscalls.c \
  $(RTOS)/tasks.c \
  $(RTOS)/list.c \
  $(RTOS)/queue.c \
  $(RTOS)/portable/GCC/ARM_CM0/port.c \
  $(RTOS)/portable/GCC/ARM_CM0/portasm.c \
  $(RTOS)/portable/MemMang/heap_4.c

CUBE_SRC := \
  Core/Src/main.c \
  Core/Src/gpio.c \
  Core/Src/adc.c \
  Core/Src/i2c.c \
  Core/Src/spi.c \
  Core/Src/tim.c \
  Core/Src/usart.c \
  Core/Src/stm32c0xx_it.c \
  Core/Src/stm32c0xx_hal_msp.c

OWN_SRC := \
  $(wildcard Interfaces/Src/*.c) \
  $(wildcard Devices/Src/*.c) \
  $(wildcard Platform/Src/*.c) \
  $(wildcard App/Src/*.c) \
  $(wildcard Os/Src/*.c)

ASM_SRC := startup_stm32c031xx.s

FW_INPUTS := $(sort $(CUBE_SRC) $(OWN_SRC) $(wildcard */Inc/*.h) $(ASM_SRC))
FW_SRC := $(shell cat $(FW_INPUTS) | sha1sum | cut -c1-8)
EXTRA_CFLAGS ?=

BASE_CFLAGS := $(MCU) $(DEFS) $(VENDOR_INC) $(OWN_INC) $(OPT) $(LTO) -g -std=gnu11 \
  -ffunction-sections -fdata-sections -MMD -MP $(EXTRA_CFLAGS)
WARN_STRICT := -Wall -Wextra -Werror
WARN_VENDOR := -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers

LDSCRIPT := STM32C031xx_FLASH.ld
LDFLAGS := $(MCU) $(OPT) $(LTO) -specs=nano.specs -T$(LDSCRIPT) -lc -lm -lnosys \
  -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref -Wl,--gc-sections -Wl,--print-memory-usage

obj = $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(basename $(1))))

VENDOR_OBJ := $(call obj,$(VENDOR_SRC))
STRICT_OBJ := $(call obj,$(CUBE_SRC) $(OWN_SRC))
ASM_OBJ := $(call obj,$(ASM_SRC))
OBJECTS := $(VENDOR_OBJ) $(STRICT_OBJ) $(ASM_OBJ)

.PHONY: all clean objects
all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin
objects: $(OBJECTS)

$(VENDOR_OBJ): $(BUILD_DIR)/%.o: %.c build.mk
	@mkdir -p $(dir $@)
	@echo "CC  $<"
	$(Q)$(CC) -c $(BASE_CFLAGS) $(WARN_VENDOR) $< -o $@

$(STRICT_OBJ): $(BUILD_DIR)/%.o: %.c build.mk
	@mkdir -p $(dir $@)
	@echo "CC  $<"
	$(Q)$(CC) -c $(BASE_CFLAGS) $(WARN_STRICT) $< -o $@

$(BUILD_DIR)/$(RTOS)/portable/GCC/ARM_CM0/portasm.o $(BUILD_DIR)/$(RTOS)/portable/GCC/ARM_CM0/port.o: BASE_CFLAGS += -fno-lto
$(call obj,$(filter $(RTOS)/%,$(VENDOR_SRC))): Os/Inc/FreeRTOSConfig.h

$(BUILD_DIR)/App/Src/app.o: BASE_CFLAGS += -DAPP_FW_SRC=\"$(FW_SRC)\"
$(BUILD_DIR)/App/Src/app.o: $(FW_INPUTS)

$(ASM_OBJ): $(BUILD_DIR)/%.o: %.s build.mk
	@mkdir -p $(dir $@)
	@echo "AS  $<"
	$(Q)$(AS) -c $(MCU) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) $(LDSCRIPT)
	@echo "LD  $@"
	$(Q)$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(Q)$(SZ) $@

$(BUILD_DIR)/%.hex: $(BUILD_DIR)/%.elf
	$(Q)$(CP) -O ihex $< $@

$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf
	$(Q)$(CP) -O binary -S $< $@

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
