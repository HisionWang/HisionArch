# HisionArch: accelerator hardware, software, and reproducible system experiments.
.DEFAULT_GOAL := help
SHELL := /bin/bash

export BUILD_DIR ?= $(CURDIR)/build
export TMPDIR ?= /tmp
export DEPS_DIR ?= $(CURDIR)/.deps
export JOBS ?= 8
export WITH_DIFFTEST ?= 1
export WITH_WAVE ?= 1
APP ?= hello
MODE ?= emu

.PHONY: deps rtl emu app run cpu-baseline rtthread-app rtthread-test clean clean-all clean-apps clean-compare help
deps:
	bash scripts/deps.sh

rtl:
	bash scripts/elaborate.sh $(MODE)

emu:
	bash scripts/build-emu.sh

app:
	bash scripts/application.sh build "$(APP)"

run:
	bash scripts/application.sh run "$(APP)"

cpu-baseline:
	$(MAKE) -C experiments/cpu-baseline run APP="$(APP)" BUILD_DIR="$(CURDIR)/experiments/cpu-baseline/build"

rtthread-app: soc-config
	$(MAKE) -C software/apps/rtthread image CROSS_COMPILE=riscv64-unknown-elf-

rtthread-test:
	$(MAKE) soc-config
	$(MAKE) soc-rtl
	$(MAKE) -C software/apps/rtthread image CROSS_COMPILE=riscv64-unknown-elf-
	$(MAKE) -C sim/soc build
	python3 software/apps/rtthread/tests/rtl_boot.py \
	  --sim build/soc-emu/soc-emu --bin software/apps/rtthread/build/rtthread.bin --shell

clean:
	bash scripts/clean.sh

clean-all:
	$(MAKE) clean
	$(MAKE) clean-apps
	$(MAKE) clean-compare

clean-apps:
	@set -e; for app in $(patsubst %/Makefile,%,$(wildcard software/apps/*/Makefile)); do \
	  $(MAKE) -C "$$app" clean; \
	done

clean-compare:
	$(MAKE) -C experiments/cpu-baseline clean BUILD_DIR="$(CURDIR)/experiments/cpu-baseline/build"

help:
	@echo "HisionArch: accelerator and memory-system research"
	@echo "make deps          Prepare and verify the clean pinned CPU submodule"
	@echo "make rtl           Generate RTL (MODE=emu, compare, fpga, or soc)"
	@echo "make emu           Build the CPU baseline simulator: build/emu"
	@echo "  WITH_DIFFTEST=0/1 WITH_WAVE=0/1 JOBS=N"
	@echo "  Tools: SBT, VERILATOR; paths: BUILD_DIR, DEPS_DIR"
	@echo "make app APP=hello Build an application in software/apps/<name>/build/"
	@echo "make run APP=hello Run an already built application and simulator"
	@echo "make rtthread-app Build the RT-Thread FPGA SoC image"
	@echo "make rtthread-test Build and boot RT-Thread in miniXiangShan RTL simulation"
	@echo "make cpu-baseline APP=coremark  Run the optional CPU comparison experiment"
	@echo "make soc-config    Generate the shared hardware/software address definitions"
	@echo "make soc-rtl       Generate CPU RTL from the prepared dependencies and SoC config"
	@echo "make soc-app       Build the UART echo / LED heartbeat application"
	@echo "make fpga-check    Validate board resources (default: XC7K325T V2.1, 2 GiB DDR)"
	@echo "make fpga-test     Test the build workflow, JTAG DDR logic and DDR reset guard offline"
	@echo "make fpga-project  Create a Vivado project from existing SoC config and RTL"
	@echo "make fpga-synth    Synthesize the existing project (JOBS=N)"
	@echo "make fpga-impl     Implement the existing synthesis result (JOBS=N)"
	@echo "make fpga-bitstream Write a bitstream from the existing routed design"
	@echo "  Each SoC/FPGA command runs only its own stage; run stages in order."
	@echo "make clean         Remove the root build/ and Scala caches"
	@echo "make clean-all     Also remove app and comparison builds; retain results and dependencies"
	@echo "make clean-apps    Remove all apps' build products"
	@echo "make clean-compare Remove comparison build products"
	@echo
	@echo "Start here: README.md and docs/README.md"

# CPU SoC uses the canonical build/ path for Tcl/RTL/software handoff.
TARGET ?= fpga/targets/xc7k325t-v2.1/target.tcl
VIVADO ?= vivado
.PHONY: soc-config soc-rtl soc-app fpga-check fpga-test fpga-project fpga-synth fpga-impl fpga-bitstream
soc-config:
	python3 scripts/soc-config.py --out "$(CURDIR)/build/soc"

soc-rtl:
	BUILD_DIR="$(CURDIR)/build" bash scripts/elaborate.sh soc

soc-app:
	$(MAKE) -C software/apps/soc_demo image

fpga-check:
	tclsh fpga/scripts/check_target.tcl "$(TARGET)"

fpga-test:
	python3 fpga/tests/workflow_test.py
	tclsh fpga/tests/jtag_ddr_test.tcl
	tclsh fpga/tests/jtag_load_test.tcl
	bash fpga/tests/check_ddr_guard.sh
	bash fpga/tests/check_sysctrl_timer.sh

fpga-project:
	$(VIVADO) -mode batch -nojournal -nolog -source fpga/scripts/create_project.tcl -tclargs "$(TARGET)"

fpga-synth:
	$(VIVADO) -mode batch -nojournal -nolog -source fpga/scripts/run_stage.tcl -tclargs "$(TARGET)" synth "$(JOBS)"

fpga-impl:
	$(VIVADO) -mode batch -nojournal -nolog -source fpga/scripts/run_stage.tcl -tclargs "$(TARGET)" impl "$(JOBS)"

fpga-bitstream:
	$(VIVADO) -mode batch -nojournal -nolog -source fpga/scripts/run_stage.tcl -tclargs "$(TARGET)" bitstream
