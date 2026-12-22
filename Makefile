# HemoPulse — Firmware Cross-Build Makefile
#
# Target: ARM Cortex-M4 on QEMU mps2-an386 (soft-ABI, zero FPU, static-only)
# Uses vendored FreeRTOS-Kernel V11.3.0 portable/GCC/ARM_CM3/port.c
# (NEVER ARM_CM4F — avoids injecting FPU/VFP instructions).

CROSS     ?= arm-none-eabi-
CC        := $(CROSS)gcc
NM        := $(CROSS)nm
OBJDUMP   := $(CROSS)objdump
SIZE      := $(CROSS)size

BUILD_DIR     := build
OBJ_DIR       := $(BUILD_DIR)/obj
FREERTOS_DIR  := third_party/FreeRTOS-Kernel
FREERTOS_PORT := $(FREERTOS_DIR)/portable/GCC/ARM_CM3
LINKER_SCRIPT := firmware/linker.ld
ELF           := $(BUILD_DIR)/hemopulse.elf
MAP           := $(BUILD_DIR)/hemopulse.map

# Hard RAM limits (bytes): target <= 28,672, hard PS limit < 32,768
RAM_TARGET_BYTES     := 28672
RAM_HARD_LIMIT_BYTES := 32768

# Required cross-compiler flags (AGENTS.md §1 & §2)
ARCH_FLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft
WARN_FLAGS := -Wall -Wextra -Werror -Wdouble-promotion
CFLAGS     := $(ARCH_FLAGS) -std=c11 -Os -ffreestanding -ffunction-sections -fdata-sections $(WARN_FLAGS)
INCLUDES   := -Ifirmware/include -I$(FREERTOS_DIR)/include -I$(FREERTOS_PORT)
LDFLAGS    := $(ARCH_FLAGS) -T $(LINKER_SCRIPT) -nostdlib -Wl,--gc-sections -Wl,-Map=$(MAP)
LDLIBS     := -lgcc

# FreeRTOS V11.3.0 core + ARM_CM3 port (explicitly NO heap_x.c)
FREERTOS_SRCS := \
	$(FREERTOS_DIR)/tasks.c \
	$(FREERTOS_DIR)/queue.c \
	$(FREERTOS_DIR)/list.c \
	$(FREERTOS_PORT)/port.c

FREERTOS_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(FREERTOS_SRCS))

# Application firmware sources (empty until Phase 1 implementation)
FW_SRCS := $(sort $(wildcard firmware/src/*.c))
FW_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(FW_SRCS))

BANNED_SYMS_REGEX := '(__aeabi_f|__aeabi_d|\bmalloc\b|\bcalloc\b|\brealloc\b|\bfree\b)'
VFP_OPCODE_REGEX  := '\tv[a-z]+(\.[a-z0-9]+)?\t'

.PHONY: all headers-check freertos-objs check-freertos firmware check-fw clean

all: headers-check check-freertos
ifneq ($(strip $(FW_SRCS)),)
all: firmware check-fw
endif

$(OBJ_DIR)/%.o: %.c firmware/include/FreeRTOSConfig.h firmware/include/hp_contract.h firmware/include/hp_q16.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

headers-check:
	@printf '%s\n' \
		'#include "FreeRTOS.h"' \
		'#include "task.h"' \
		'#include "queue.h"' \
		'#include "hp_contract.h"' \
		'#include "hp_q16.h"' \
		'hp_q16_t _hp_hdr_smoke(hp_q16_t a, hp_q16_t b, uint16_t *f) {' \
		'  hp_q16_t s = hp_q16_add_sat(a, b, f);' \
		'  hp_q16_t d = hp_q16_sub_sat(s, b, f);' \
		'  hp_q16_t m = hp_q16_mul_sat(d, HP_Q16_ONE, f);' \
		'  (void)hp_q16_hist_bin(m);' \
		'  return hp_q16_div_recip_sat(m, HP_Q16_ONE, f);' \
		'}' | $(CC) $(CFLAGS) $(INCLUDES) -fsyntax-only -x c -
	@echo "[PASS] headers-check (FreeRTOSConfig.h, hp_contract.h, hp_q16.h)"

freertos-objs: $(FREERTOS_OBJS)

check-freertos: $(FREERTOS_OBJS)
	@for o in $(FREERTOS_OBJS); do \
		if $(OBJDUMP) -d "$$o" | grep -qP $(VFP_OPCODE_REGEX); then \
			echo "[FAIL] VFP opcode found in $$o"; exit 1; \
		fi; \
		if $(NM) "$$o" | grep -qE $(BANNED_SYMS_REGEX); then \
			echo "[FAIL] banned symbol found in $$o"; $(NM) "$$o" | grep -E $(BANNED_SYMS_REGEX); exit 1; \
		fi; \
	done
	@echo "[PASS] check-freertos (ARM_CM3, zero VFP, zero soft-float, zero heap)"

firmware: $(ELF)

$(ELF): $(FREERTOS_OBJS) $(FW_OBJS) $(LINKER_SCRIPT)
ifeq ($(strip $(FW_SRCS)),)
	@echo "[ERROR] No firmware/src/*.c files yet — scaffold only."
	@exit 1
else
	@mkdir -p $(BUILD_DIR)
	$(CC) $(LDFLAGS) $(FW_OBJS) $(FREERTOS_OBJS) $(LDLIBS) -o $@
	@echo "[PASS] built $@"
endif

check-fw: $(ELF)
	@$(SIZE) $(ELF)
	@if $(OBJDUMP) -d $(ELF) | grep -qP $(VFP_OPCODE_REGEX); then \
		echo "[FAIL] VFP opcode found in $(ELF)"; exit 1; \
	fi
	@if $(NM) $(ELF) | grep -qE $(BANNED_SYMS_REGEX); then \
		echo "[FAIL] banned float/heap symbol found in $(ELF)"; \
		$(NM) $(ELF) | grep -E $(BANNED_SYMS_REGEX); exit 1; \
	fi
	@if $(NM) $(ELF) | grep -qE '__aeabi_ldivmod'; then \
		echo "[WARN] __aeabi_ldivmod present — verify it is NOT in classify path"; \
	fi
	@RAM=$$($(SIZE) $(ELF) | awk 'NR==2 {print $$2 + $$3}'); \
	echo "RAM (data+bss+stack) = $$RAM bytes (target <= $(RAM_TARGET_BYTES), hard < $(RAM_HARD_LIMIT_BYTES))"; \
	if [ "$$RAM" -ge "$(RAM_HARD_LIMIT_BYTES)" ]; then \
		echo "[FAIL] RAM exceeds hard PS limit"; exit 1; \
	fi; \
	if [ "$$RAM" -gt "$(RAM_TARGET_BYTES)" ]; then \
		echo "[FAIL] RAM exceeds internal target"; exit 1; \
	fi
	@echo "[PASS] check-fw"

clean:
	rm -rf $(BUILD_DIR)
