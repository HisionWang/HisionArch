/* User-mode test entry: Linux syscalls only in qemu_platform.c.
 * The inference code and RV64IM software float helpers match the board. */
.section .text.init,"ax",@progbits
.globl _start
_start:
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la sp, _stack_top
    call main
    li a7, 93
    ecall
1:  j 1b
