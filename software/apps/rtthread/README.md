# HisionArch RT-Thread BSP

This app runs the upstream RT-Thread 4.1.1 kernel on the HisionArch RV64 CPU in
machine mode. It boots from DDR at `0x80000000`, uses the shared UART and GPIO
map, and receives a 100 Hz RT-Thread tick from the SYSCTRL `mtime/mtimecmp`
registers. No SBI, MMU, heap, filesystem, device framework, or floating-point
state is required by this configuration.

## Build

From the repository root:

```sh
make soc-config
make rtthread-app
```

Or directly with the GNU bare-metal toolchain:

```sh
make -C software/apps/rtthread image CROSS_COMPILE=riscv64-unknown-elf-
```

The output is under `software/apps/rtthread/build/`: `rtthread.elf` is the
linked image, `rtthread.bin` is the raw DDR image for JTAG, `rtthread.hex` can be
used by simulations that load hex data, `rtthread.txt` is disassembly, and
`rtthread.memory.txt` lists symbols and the end of the statically allocated RAM
image. All kernel thread stacks and IPC objects are statically allocated.

## BSP layout

- `vendor/include` and `vendor/src` contain the minimal kernel subset from the
  official RT-Thread repository. `vendor/SOURCE.txt` records the immutable
  upstream commit, `vendor/LICENSE` retains Apache-2.0 terms, and
  `vendor/SHA256SUMS` allows checking that source subset before building.
- `rtconfig.h` selects an integer-only 64-bit single-core kernel with 32
  priorities, 100 ticks per second, semaphores, console formatting, and the
  software timer service.
- `port/start.S` disables interrupts, sets `gp` and the boot stack, clears BSS,
  installs direct `mtvec`, and enters C startup.
- `port/context.S` saves x1-x31, `mepc`, and `mstatus` in a 272-byte aligned
  frame. It implements interrupt masking and the RT-Thread cooperative and
  first-thread context-switch hooks.
- `port/cpuport.c` builds initial thread frames and dispatches MTIP traps into
  RT-Thread's interrupt accounting and scheduler.
- `port/board.c` reads the platform clock, drives the shared UART/LED helpers,
  and programs `mtimecmp` for a periodic tick. If servicing an interrupt was
  delayed, it advances the compare deadline and accounts for each elapsed tick.
- `main.c` starts static worker, shell, heartbeat, and software-timer threads.
  On boot it checks tick delays, same-priority time slicing with assembly
  register preservation, semaphore timeouts, and a software timer callback that
  wakes a waiting thread. The serial shell provides `help`, `ps`, `tick`, `test`,
  `led 0`, and `led 1`.

The `test` command repeats the checks. A successful run prints
`RTTHREAD_SELFTEST PASS`; any assertion, unexpected trap, or failed check prints
`RTTHREAD_SELFTEST FAIL` and leaves the failure reason on UART.

## Validation and FPGA startup

`make rtthread-test` builds the RTL and boots the raw image in the Verilated SoC
simulation with behavioral DDR, UART, GPIO, and timer models. A passing run must
show each `CHECK ... PASS`, `RTTHREAD_SELFTEST PASS`, and `SOC_RTL_PASS`. The
simulator confirms timer writes/interrupt edges and can inject shell input with
`HISION_UART_INPUT='test\r'` for an interactive command check. It does not
represent Vivado implementation, DDR training, board wiring, or measured UART
baud accuracy.

Physical FPGA verification requires a bitstream that contains the SYSCTRL
mtime timer. Follow [the full bring-up and porting guide](../../../docs/howto/rtthread-fpga.md)
to rebuild the configured board, program it, load `rtthread.bin` through the
JTAG AXI Tcl flow, release the CPU, and observe the boot checks on the USB UART.
The image assumes a 1 MHz SoC clock for the RTL test only; on FPGA the BSP reads
`SYS_CLOCK_HZ` at runtime and calculates the compare interval from the clock
actually configured in the design.
