.DEFAULT_GOAL := build
SHELL := /bin/bash
ROOT := $(abspath ../..)
RTL := $(ROOT)/build/rtl/soc
OUT := $(ROOT)/build/soc-emu
VERILATOR ?= verilator
JOBS ?= 8
export TMPDIR := $(OUT)/tmp
.PHONY: build
build:
	@test -f "$(RTL)/core_top.v" || { echo 'Run make soc-rtl first'; exit 1; }
	python3 "$(ROOT)/scripts/soc-config.py" --out "$(ROOT)/build/soc" --check
	mkdir -p "$(OUT)/tmp"
	$(VERILATOR) --cc --exe --build -j $(JOBS) --assert --top-module core_top \
	  -Wno-fatal -Wno-lint -Wno-style --Mdir "$(OUT)" \
	  -CFLAGS "-std=c++17 -O2 -I$(ROOT)/build/soc" \
	  "$(RTL)/"*.v "$(CURDIR)/main.cpp" -o soc-emu
