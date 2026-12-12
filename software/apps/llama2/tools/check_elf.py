#!/usr/bin/env python3
"""Fail if the final linked image contains unsupported ISA opcodes or layout."""
import argparse
import re
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--objdump", required=True)
p.add_argument("--nm", required=True)
p.add_argument("elf")
a = p.parse_args()
dis = subprocess.check_output([a.objdump, "-d", a.elf], text=True)
# RV64I/M and SYSTEM/MISC-MEM only, including libgcc (no C/F/D/A/V).
allowed = {0x03, 0x0f, 0x13, 0x17, 0x1b, 0x23, 0x33, 0x37,
           0x3b, 0x63, 0x67, 0x6f, 0x73}
count = 0
for line in dis.splitlines():
    match = re.match(r"\s*[0-9a-f]+:\s+([0-9a-f]{4,8})\s", line)
    if not match:
        continue
    word = int(match[1], 16)
    if len(match[1]) != 8 or word & 3 != 3 or word & 0x7f not in allowed:
        raise SystemExit(f"Unsupported instruction: {line}")
    # Reserved I/M integer funct7 values would imply an unrequested extension.
    opcode = word & 0x7f
    if opcode in (0x33, 0x3b) and word >> 25 not in (0, 1, 0x20):
        raise SystemExit(f"Unsupported integer extension: {line}")
    count += 1
symbols = {}
for line in subprocess.check_output([a.nm, "-n", a.elf], text=True).splitlines():
    parts = line.split()
    if len(parts) == 3:
        symbols[parts[2]] = int(parts[0], 16)
if (not count or symbols.get("_start") != 0x80000000 or
        not 0x80000000 < symbols.get("__app_ram_end", 0) <= 0x100000000):
    raise SystemExit("Invalid entry point, DDR bounds, or empty disassembly")
if "__addsf3" not in symbols or "__mulsf3" not in symbols:
    raise SystemExit("Expected software FP32 arithmetic helpers are absent")
print(f"PASS: {count} RV64IM/Zicsr/Zifencei instructions; no C/F/D/A/V; "
      f"entry=0x80000000 RAM end=0x{symbols['__app_ram_end']:x}")
