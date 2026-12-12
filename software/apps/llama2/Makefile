.DEFAULT_GOAL := image
.DELETE_ON_ERROR:
SHELL := /bin/bash
.SHELLFLAGS := -e -o pipefail -c
HISION_ROOT := $(abspath ../../..)
APP_BUILD := $(CURDIR)/build
MAP_DIR := $(HISION_ROOT)/build/soc
DRIVERS := $(HISION_ROOT)/software/drivers/soc
ASSET_DIR ?= $(CURDIR)/assets
MODEL ?= $(ASSET_DIR)/stories15M.bin
TOKENIZER ?= $(ASSET_DIR)/tokenizer.bin
PROMPT ?= Once upon a time
STEPS ?= 32
HOST_CC ?= cc
CROSS_COMPILE ?= riscv64-unknown-elf-
RISCV_CC ?= $(CROSS_COMPILE)gcc
RISCV_OBJCOPY ?= $(CROSS_COMPILE)objcopy
RISCV_OBJDUMP ?= $(CROSS_COMPILE)objdump
RISCV_NM ?= $(CROSS_COMPILE)nm
ARCH := -march=rv64im_zicsr_zifencei -mabi=lp64
FLAGS := -O2 -g -Wall -Wextra $(ARCH) -mcmodel=medany -msmall-data-limit=0 \
  -mno-relax -ffreestanding -fno-builtin -fno-stack-protector -ffp-contract=off \
  -fno-fast-math -ffunction-sections -fdata-sections -nostdlib -static
HOST_FLAGS := -O2 -g -ffp-contract=off -fno-fast-math
CORE := $(CURDIR)/llama.c $(CURDIR)/math.c $(CURDIR)/tokenizer.c
STRINGS := $(HISION_ROOT)/software/runtime/minilibc.c
SRCS := $(CORE) $(CURDIR)/console.c $(CURDIR)/main.c $(CURDIR)/platform.c $(CURDIR)/start.S $(STRINGS) $(DRIVERS)/soc.c
INPUTS := $(SRCS) llama.h link.ld Makefile $(DRIVERS)/soc.h $(MAP_DIR)/hision_soc_map.h
# Keep compiler temporary files off the system /tmp (which can be small/full).
export TMPDIR := $(APP_BUILD)/tmp
# Shell quoting for user-supplied paths/prompt: do not interpret dollar/backticks.
quote = '$(subst ','"'"',$(1))'

.PHONY: fetch-assets verify-assets assets image host-check console-check qemu-check clean FORCE
$(APP_BUILD):
	mkdir -p "$@/tmp"

# Explicit asset preparation; image never implicitly builds/repackages assets.
fetch-assets:
	python3 tools/fetch_assets.py --model $(call quote,$(MODEL)) --tokenizer $(call quote,$(TOKENIZER))

verify-assets:
	python3 tools/verify_assets.py --model $(call quote,$(MODEL)) --tokenizer $(call quote,$(TOKENIZER))

$(APP_BUILD)/prepare: tools/prepare.c vendor/run.c | $(APP_BUILD)
	$(HOST_CC) $(HOST_FLAGS) "$<" -lm -o "$@"
$(APP_BUILD)/reference: vendor/run.c | $(APP_BUILD)
	$(HOST_CC) $(HOST_FLAGS) "$<" -lm -o "$@"
assets: $(APP_BUILD)/prepare
	python3 tools/pack.py --model $(call quote,$(MODEL)) --tokenizer $(call quote,$(TOKENIZER)) \
	  --prepare "$(APP_BUILD)/prepare" --out "$(APP_BUILD)" \
	  --prompt $(call quote,$(PROMPT)) --steps $(call quote,$(STEPS))

$(APP_BUILD)/.config: FORCE | $(APP_BUILD)
	@test -f "$(APP_BUILD)/assets.bin" -a -f "$(APP_BUILD)/assets.S" || \
	  { echo 'Run make -C software/apps/llama2 assets first'; exit 1; }
	python3 "$(HISION_ROOT)/scripts/soc-config.py" --out "$(MAP_DIR)" --check
	@test "$$(python3 "$(HISION_ROOT)/scripts/soc-config.py" --get reset_pc)" = 0x80000000 || \
	  { echo 'This application targets DDR/reset at 0x80000000'; exit 1; }
	@key=$$(python3 "$(HISION_ROOT)/scripts/fingerprint.py" \
	  --value="$(RISCV_CC),$(FLAGS),$$($(RISCV_CC) --version | head -1)" \
	  $(INPUTS) "$(APP_BUILD)/assets.bin" "$(APP_BUILD)/assets.S"); \
	if [[ ! -f "$@" || "$$(cat "$@")" != "$$key" ]]; then printf '%s\n' "$$key" > "$@"; fi
$(APP_BUILD)/llama2.elf: $(APP_BUILD)/.config
	cd "$(APP_BUILD)" && $(RISCV_CC) $(FLAGS) -I"$(CURDIR)" -I"$(DRIVERS)" -I"$(MAP_DIR)" \
	  -Wl,--build-id=none,--gc-sections,-Map,llama2.map -T "$(CURDIR)/link.ld" \
	  $(SRCS) assets.S -lgcc -o "$@"
$(APP_BUILD)/llama2.bin: $(APP_BUILD)/llama2.elf
	$(RISCV_OBJCOPY) -O binary "$<" "$@"
$(APP_BUILD)/llama2.txt: $(APP_BUILD)/llama2.elf
	$(RISCV_OBJDUMP) -d "$<" > "$@"
$(APP_BUILD)/llama2.memory.txt: $(APP_BUILD)/llama2.elf
	$(RISCV_NM) -n "$<" > "$@"
image: $(APP_BUILD)/llama2.bin $(APP_BUILD)/llama2.txt $(APP_BUILD)/llama2.memory.txt
	python3 tools/check_elf.py --objdump $(call quote,$(RISCV_OBJDUMP)) --nm $(call quote,$(RISCV_NM)) "$(APP_BUILD)/llama2.elf"
	@echo "JTAG image (includes model): $(APP_BUILD)/llama2.bin"
	@echo 'Interactive UART: enter prompts at llama>; /steps N changes the generation limit'

$(APP_BUILD)/compare: tests/compare.c $(CORE) llama.h vendor/run.c | $(APP_BUILD)
	$(HOST_CC) $(HOST_FLAGS) -I. tests/compare.c $(CORE) -lm -o "$@"
host-check: $(APP_BUILD)/compare
	@test -f "$(APP_BUILD)/assets.bin" || { echo 'Run assets first'; exit 1; }
	"$(APP_BUILD)/compare" "$(APP_BUILD)/assets.bin" $(call quote,$(MODEL)) $(call quote,$(TOKENIZER))

$(APP_BUILD)/console-test: tests/console.c console.c llama.h | $(APP_BUILD)
	$(HOST_CC) $(HOST_FLAGS) -Wall -Wextra -I. tests/console.c console.c -o "$@"
console-check: $(APP_BUILD)/console-test
	"$<"

$(APP_BUILD)/qemu.elf: $(APP_BUILD)/.config tests/qemu_start.S tests/qemu_platform.c
	cd "$(APP_BUILD)" && $(RISCV_CC) $(FLAGS) -I"$(CURDIR)" \
	  -Wl,--build-id=none,--gc-sections,-Map,qemu.map -T "$(CURDIR)/link.ld" \
	  $(CORE) "$(CURDIR)/console.c" "$(CURDIR)/main.c" $(STRINGS) "$(CURDIR)/tests/qemu_start.S" \
	  "$(CURDIR)/tests/qemu_platform.c" assets.S -lgcc -o "$@"
qemu-check: $(APP_BUILD)/qemu.elf $(APP_BUILD)/reference
	python3 tests/interactive.py --elf "$<" --reference "$(APP_BUILD)/reference" \
	  --model $(call quote,$(MODEL)) --tokenizer $(call quote,$(TOKENIZER)) --out "$(APP_BUILD)"

clean:
	rm -rf -- "$(APP_BUILD)"
