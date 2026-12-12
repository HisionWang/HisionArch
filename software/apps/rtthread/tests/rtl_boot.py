#!/usr/bin/env python3
"""Boot the actual RT-Thread BIN in miniXiangShan RTL and check UART evidence."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys


def run(sim, image, cycles, *, env=None, timeout=None):
    return subprocess.run([str(sim), str(image), str(cycles)], text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          env=env, timeout=timeout)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sim", type=Path, required=True)
    parser.add_argument("--bin", dest="image", type=Path, required=True)
    parser.add_argument("--cycles", type=int, default=20_000_000)
    parser.add_argument("--negative-cycles", type=int, default=250_000)
    parser.add_argument("--shell", action="store_true",
                        help="also inject `test` at the UART shell and rerun selftest")
    args = parser.parse_args()
    sim, image = args.sim.resolve(), args.image.resolve()
    if not sim.is_file() or not image.is_file():
        parser.error("simulation binary and RT-Thread BIN must exist")
    logs = image.parent

    boot = run(sim, image, args.cycles, timeout=900)
    (logs / "rtl-boot.log").write_text(boot.stdout)
    if boot.returncode != 0:
        sys.stderr.write(boot.stdout[-8000:])
        raise SystemExit("RT-Thread failed to boot and pass its scheduler selftest")
    required = ("RTTHREAD_SELFTEST BEGIN", "CHECK preemption/context PASS",
                "CHECK semaphore timeout PASS", "CHECK soft timer / semaphore wakeup PASS",
                "RTTHREAD_SELFTEST PASS")
    for text in required:
        if text not in boot.stdout:
            raise SystemExit(f"Missing UART selftest evidence: {text}")
    metrics = re.search(r"SOC_RTL_PASS cycles=(\d+) timer_edges=(\d+) timer_writes=(\d+)", boot.stdout)
    if not metrics or int(metrics.group(2)) < 1 or int(metrics.group(3)) < 2:
        raise SystemExit("No observed machine-timer interrupt and compare programming")
    print(f"RTTHREAD_BOOT_PASS cycles={metrics.group(1)} timer_edges={metrics.group(2)} "
          f"timer_writes={metrics.group(3)}")

    if args.shell:
        env = os.environ.copy()
        env.update(HISION_UART_INPUT="test\r", HISION_EXPECT_COUNT="2")
        shell = run(sim, image, args.cycles, env=env, timeout=900)
        (logs / "rtl-shell.log").write_text(shell.stdout)
        if shell.returncode or shell.stdout.count("RTTHREAD_SELFTEST PASS") < 2:
            sys.stderr.write(shell.stdout[-8000:])
            raise SystemExit("UART shell did not execute and pass the repeated selftest")
        if "SOC_RTL_PASS" not in shell.stdout:
            raise SystemExit("Shell run ended without RTL success metrics")
        print("RTTHREAD_SHELL_PASS injected=test")

    env = os.environ.copy()
    env["HISION_DISABLE_TIMER_IRQ"] = "1"
    negative = run(sim, image, args.negative_cycles, env=env, timeout=300)
    (logs / "rtl-no-timer.log").write_text(negative.stdout)
    if negative.returncode != 2 or "SOC_RTL_TIMEOUT" not in negative.stdout:
        sys.stderr.write(negative.stdout[-8000:])
        raise SystemExit("Disabling MTIP did not stop RT-Thread before the timed selftest")
    if "RTTHREAD_SELFTEST PASS" in negative.stdout:
        raise SystemExit("Selftest passed while machine timer interrupts were disabled")
    print("RTTHREAD_TIMER_NEGATIVE_PASS disabled MTIP prevents tick-based scheduling")
    return 0


if __name__ == "__main__":
    main()
