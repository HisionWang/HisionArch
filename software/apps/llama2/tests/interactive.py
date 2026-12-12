#!/usr/bin/env python3
"""Drive the RISC-V interactive binary, including input while it computes."""
import argparse
import os
from pathlib import Path
import select
import subprocess
import time

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--elf", required=True)
p.add_argument("--reference", required=True)
p.add_argument("--model", required=True)
p.add_argument("--tokenizer", required=True)
p.add_argument("--out", type=Path, required=True)
a = p.parse_args()
child = subprocess.Popen(["qemu-riscv64", a.elf], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0)
output = bytearray()
cursor = 0

def until(marker, timeout=180):
    global cursor
    start = cursor
    limit = time.monotonic() + timeout
    while True:
        at = output.find(marker, start)
        if at >= 0:
            cursor = at + len(marker)
            return bytes(output[start:cursor])
        if time.monotonic() > limit:
            raise AssertionError(f"timeout waiting for {marker!r}")
        ready, _, _ = select.select([child.stdout], [], [], 1)
        if ready:
            data = os.read(child.stdout.fileno(), 4096)
            if not data:
                raise AssertionError(f"unexpected exit {child.poll()}: {child.stderr.read()!r}")
            output.extend(data)

def send(s):
    child.stdin.write(s)
    child.stdin.flush()

def reference(prompt, steps):
    return subprocess.check_output([a.reference, a.model, "-z", a.tokenizer,
                                    "-t", "0", "-n", str(steps), "-i", prompt],
                                   stderr=subprocess.DEVNULL)

try:
    until(b"llama> ")
    send(b"/steps 12\r\n")
    until(b"Total steps: 12"); until(b"llama> ")
    send(b"Once upon a time\r\n")
    until(b"--- text ---\n")
    # This prompt arrives during the first request, not after it finishes.
    send(b"One day, a little cat\n")
    text = until(b"\n--- done ---\n").split(b"\n--- done ---\n")[0]
    assert text + b"\n" == reference("Once upon a time", 12)
    until(b"Prompt: One day, a little cat"); until(b"--- text ---\n")
    text = until(b"\n--- done ---\n").split(b"\n--- done ---\n")[0]
    assert text + b"\n" == reference("One day, a little cat", 12)
    until(b"llama> ")
    send(b"/steps 256\n")
    until(b"Total steps: 256"); until(b"llama> ")
    send(b"A small dog\n"); until(b"--- text ---\n")
    send(b"\x03")
    until(b"--- cancelled ---", timeout=30); until(b"llama> ")
    send(b"/steps 12\n"); until(b"Total steps: 12"); until(b"llama> ")
    send(b"Once upon a time\n"); until(b"--- text ---\n")
    text = until(b"\n--- done ---\n").split(b"\n--- done ---\n")[0]
    assert text + b"\n" == reference("Once upon a time", 12)
    until(b"llama> ")
    send(b"/steps 99999999999\n")
    until(b"ERROR: use /steps"); until(b"llama> ")
    child.stdin.close()
    child.wait(timeout=10)
    assert child.returncode == 0
    print("PASS: RV64IM serial prompts, queued input during inference, Ctrl-C, restart, limits and EOF")
finally:
    if child.poll() is None:
        child.kill(); child.wait()
    output.extend(child.stdout.read())
    (a.out / "qemu-interactive.log").write_bytes(output)
