#!/usr/bin/env bash
set -euo pipefail
repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
test_build="${BUILD_DIR:-$repo_root/build}/fpga-tests/ddr-guard"
mkdir -p "$test_build"
# Keep the compiler cache with the test artifacts unless explicitly configured.
export CCACHE_DIR="${CCACHE_DIR:-$test_build/ccache}"
if ! "${VERILATOR:-verilator}" --cc --exe --build -j 2 -Wall \
    --top-module hision_ddr_guard --Mdir "$test_build" -o test_ddr_guard \
    "$repo_root/fpga/targets/xc7k325t-v2.1/hision_ddr_guard.sv" \
    "$repo_root/fpga/tests/ddr_guard_test.cpp" >"$test_build/build.log" 2>&1; then
    cat "$test_build/build.log"
    exit 1
fi
"$test_build/test_ddr_guard"
