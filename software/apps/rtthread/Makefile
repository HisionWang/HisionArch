.DEFAULT_GOAL := image
.DELETE_ON_ERROR:
SHELL := /bin/bash
.SHELLFLAGS := -e -o pipefail -c
HISION_ROOT := $(abspath ../../..)
APP_BUILD := $(CURDIR)/build
MAP_DIR := $(HISION_ROOT)/build/soc
DRIVERS := $(HISION_ROOT)/software/drivers/soc
CROSS_COMPILE ?= riscv64-unknown-elf-
RISCV_CC ?= $(CROSS_COMPILE)gcc
RISCV_OBJCOPY ?= $(CROSS_COMPILE)objcopy
RISCV_OBJDUMP ?= $(CROSS_COMPILE)objdump
RISCV_NM ?= $(CROSS_COMPILE)nm
RISCV_SIZE ?= $(CROSS_COMPILE)size
CFLAGS ?= -O2 -Wall -Wextra
FLAGS := -march=rv64im_zicsr_zifencei -mabi=lp64 -mcmodel=medany \
  -msmall-data-limit=0 -mno-relax -ffreestanding -fno-builtin -nostdlib -static \
  -ffunction-sections -fdata-sections
INCLUDES := -I. -Iport -Ivendor/include -I"$(DRIVERS)" -I"$(MAP_DIR)"
SRCS := main.c $(wildcard port/*.c port/*.S vendor/src/*.c) $(DRIVERS)/soc.c
INPUTS := $(SRCS) $(wildcard port/*.h vendor/include/*.h) rtconfig.h port/link.ld Makefile \
  $(DRIVERS)/soc.h $(HISION_ROOT)/hardware/soc/config/base.json \
  $(HISION_ROOT)/scripts/soc-config.py $(MAP_DIR)/hision_soc_map.h
export TMPDIR := $(APP_BUILD)/tmp
.PHONY: image clean verify-vendor FORCE
$(APP_BUILD):
	mkdir -p "$@/tmp"
verify-vendor:
	cd vendor && sha256sum --check --quiet SHA256SUMS
$(APP_BUILD)/.config: FORCE | $(APP_BUILD) verify-vendor
	python3 "$(HISION_ROOT)/scripts/soc-config.py" --out "$(MAP_DIR)"
	@key=$$(python3 "$(HISION_ROOT)/scripts/fingerprint.py" \
	  --value="$(RISCV_CC),$(FLAGS),$(CFLAGS),$$($(RISCV_CC) --version | head -1)" $(INPUTS)); \
	if [[ ! -f "$@" || "$$(cat "$@")" != "$$key" ]]; then printf '%s\n' "$$key" > "$@"; fi
$(APP_BUILD)/rtthread.elf: $(APP_BUILD)/.config
	$(RISCV_CC) $(FLAGS) $(CFLAGS) $(INCLUDES) -Wl,--build-id=none,--gc-sections \
	  -Wl,--defsym=__ddr_base=$$(python3 "$(HISION_ROOT)/scripts/soc-config.py" --get ddr_base) \
	  -Wl,-Map,$(APP_BUILD)/rtthread.map -T port/link.ld $(SRCS) -lgcc -o "$@.tmp"
	mv "$@.tmp" "$@"
$(APP_BUILD)/rtthread.bin: $(APP_BUILD)/rtthread.elf
	$(RISCV_OBJCOPY) -O binary "$<" "$@"
$(APP_BUILD)/rtthread.hex: $(APP_BUILD)/rtthread.bin
	python3 "$(HISION_ROOT)/software/runtime/bin2hex.py" "$<" "$@"
$(APP_BUILD)/rtthread.txt: $(APP_BUILD)/rtthread.elf
	$(RISCV_OBJDUMP) -d "$<" > "$@"
$(APP_BUILD)/rtthread.memory.txt: $(APP_BUILD)/rtthread.elf
	$(RISCV_NM) -n "$<" > "$@"
image: $(APP_BUILD)/rtthread.bin $(APP_BUILD)/rtthread.hex $(APP_BUILD)/rtthread.txt $(APP_BUILD)/rtthread.memory.txt
	$(RISCV_SIZE) "$(APP_BUILD)/rtthread.elf"
	@printf '%s\n' 'RT-Thread=v4.1.1 aab2428d4177a02cd3b0fd020e47a88de379a6ab' \
	  'RISCV_CC=$(RISCV_CC)' 'FLAGS=$(FLAGS) $(CFLAGS)' \
	  "CONFIG=$$(cat '$(APP_BUILD)/.config')" > "$(APP_BUILD)/build-info.txt"
	@echo "FPGA/JTAG image: $(APP_BUILD)/rtthread.bin"
clean:
	rm -rf -- "$(APP_BUILD)"
