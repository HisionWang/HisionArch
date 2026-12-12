/*
 * Integer-only RV64 M-mode context, 34 XLEN slots / 272 bytes.
 * Slots 0..31 correspond to x0..x31; 32=mepc, 33=mstatus.
 * Original sp is slot 2. The frame and all C call sites remain 16-byte aligned.
 */
.section .text
.align 2
.macro SAVE_GPRS
    addi sp, sp, -272
    sd zero,   0(sp)
    sd ra,     8(sp)
    sd gp,    24(sp)
    sd tp,    32(sp)
    sd t0,    40(sp)
    addi t0, sp, 272
    sd t0,    16(sp)
    sd t1,    48(sp)
    sd t2,    56(sp)
    sd s0,    64(sp)
    sd s1,    72(sp)
    sd a0,    80(sp)
    sd a1,    88(sp)
    sd a2,    96(sp)
    sd a3,   104(sp)
    sd a4,   112(sp)
    sd a5,   120(sp)
    sd a6,   128(sp)
    sd a7,   136(sp)
    sd s2,   144(sp)
    sd s3,   152(sp)
    sd s4,   160(sp)
    sd s5,   168(sp)
    sd s6,   176(sp)
    sd s7,   184(sp)
    sd s8,   192(sp)
    sd s9,   200(sp)
    sd s10,  208(sp)
    sd s11,  216(sp)
    sd t3,   224(sp)
    sd t4,   232(sp)
    sd t5,   240(sp)
    sd t6,   248(sp)
.endm

.globl rt_hw_interrupt_disable
rt_hw_interrupt_disable:
    csrrci a0, mstatus, 8
    ret
.globl rt_hw_interrupt_enable
rt_hw_interrupt_enable:
    andi a0, a0, 8
    beqz a0, 1f
    csrsi mstatus, 8
    ret
1:
    csrci mstatus, 8
    ret

.globl rt_hw_context_switch
rt_hw_context_switch:
    SAVE_GPRS
    sd ra, 256(sp)
    csrr t0, mstatus
    /* Return from mret with the caller's current interrupt state. */
    andi t1, t0, 8
    slli t1, t1, 4
    li t2, -137
    and t0, t0, t2
    or t0, t0, t1
    li t1, 0x1800
    or t0, t0, t1
    sd t0, 264(sp)
    sd sp, 0(a0)
    ld sp, 0(a1)
    j rt_hw_context_restore

.globl rt_hw_context_switch_to
rt_hw_context_switch_to:
    ld sp, 0(a0)
    j rt_hw_context_restore

.globl rt_hw_trap_entry
.align 2
rt_hw_trap_entry:
    SAVE_GPRS
    csrr t0, mepc
    sd t0, 256(sp)
    csrr t0, mstatus
    sd t0, 264(sp)
    mv a0, sp
    call hision_trap_handler
    /* C returns either this frame or a deferred scheduler destination. */
    mv sp, a0
rt_hw_context_restore:
    ld t0, 256(sp)
    csrw mepc, t0
    ld t0, 264(sp)
    andi t0, t0, -9
    csrw mstatus, t0
    ld ra,     8(sp)
    ld gp,    24(sp)
    ld tp,    32(sp)
    ld t0,    40(sp)
    ld t1,    48(sp)
    ld t2,    56(sp)
    ld s0,    64(sp)
    ld s1,    72(sp)
    ld a0,    80(sp)
    ld a1,    88(sp)
    ld a2,    96(sp)
    ld a3,   104(sp)
    ld a4,   112(sp)
    ld a5,   120(sp)
    ld a6,   128(sp)
    ld a7,   136(sp)
    ld s2,   144(sp)
    ld s3,   152(sp)
    ld s4,   160(sp)
    ld s5,   168(sp)
    ld s6,   176(sp)
    ld s7,   184(sp)
    ld s8,   192(sp)
    ld s9,   200(sp)
    ld s10,  208(sp)
    ld s11,  216(sp)
    ld t3,   224(sp)
    ld t4,   232(sp)
    ld t5,   240(sp)
    ld t6,   248(sp)
    ld sp,    16(sp)
    mret
