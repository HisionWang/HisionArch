#!/usr/bin/env bash
set -euo pipefail
repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
test_build="${BUILD_DIR:-$repo_root/build}/fpga-tests/sysctrl-timer"
mkdir -p "$test_build/tmp" "$test_build/config"
export TMPDIR="$test_build/tmp"
export CCACHE_DIR="${CCACHE_DIR:-$test_build/ccache}"
python3 "$repo_root/scripts/soc-config.py" --out "$test_build/config"
if ! "${VERILATOR:-verilator}" --cc --exe --build -j 2 -Wall \
    -Wno-UNUSEDSIGNAL --public-flat-rw --top-module hision_sysctrl \
    -GAXI_CLOCK_HZ=25000000 -GLED_WIDTH=4 -GLED_ACTIVE_LOW=1 \
    -I"$test_build/config" -CFLAGS "-std=c++17 -I$test_build/config" \
    --Mdir "$test_build" -o test_sysctrl_timer \
    "$repo_root/hardware/soc/rtl/hision_sysctrl.sv" \
    "$repo_root/fpga/tests/sysctrl_timer_test.cpp" >"$test_build/build.log" 2>&1; then
    cat "$test_build/build.log"
    exit 1
fi
"$test_build/test_sysctrl_timer"
