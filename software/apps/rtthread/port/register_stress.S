/* Never yields or calls C; timer preemption must preserve these registers. */
.section .text
.align 2
.globl hision_register_stress
hision_register_stress:
    addi sp, sp, -96
    sd s0, 0(sp)
    sd s1, 8(sp)
    sd s2, 16(sp)
    sd s3, 24(sp)
    sd s4, 32(sp)
    sd s5, 40(sp)
    sd s6, 48(sp)
    sd s7, 56(sp)
    sd s8, 64(sp)
    sd s9, 72(sp)
    sd s10, 80(sp)
    sd s11, 88(sp)
    ld a2, 0(a0)
    ld a3, 8(a0)
    ld a4, 16(a0)
    addi s0, a1, 1
    addi s1, a1, 2
    addi s2, a1, 3
    addi s3, a1, 4
    addi s4, a1, 5
    addi s5, a1, 6
    addi s6, a1, 7
    addi s7, a1, 8
    addi s8, a1, 9
    addi s9, a1, 10
    addi s10, a1, 11
    addi s11, a1, 12
    addi t3, a1, 33
    addi t4, a1, 44
1:
    ld t0, 0(a2)
    beqz t0, 3f
    addi t1, a1, 1
    bne s0, t1, 2f
    addi t1, a1, 2
    bne s1, t1, 2f
    addi t1, a1, 3
    bne s2, t1, 2f
    addi t1, a1, 4
    bne s3, t1, 2f
    addi t1, a1, 5
    bne s4, t1, 2f
    addi t1, a1, 6
    bne s5, t1, 2f
    addi t1, a1, 7
    bne s6, t1, 2f
    addi t1, a1, 8
    bne s7, t1, 2f
    addi t1, a1, 9
    bne s8, t1, 2f
    addi t1, a1, 10
    bne s9, t1, 2f
    addi t1, a1, 11
    bne s10, t1, 2f
    addi t1, a1, 12
    bne s11, t1, 2f
    addi t1, a1, 33
    bne t3, t1, 2f
    addi t1, a1, 44
    bne t4, t1, 2f
    ld t0, 0(a3)
    addi t0, t0, 1
    sd t0, 0(a3)
    j 1b
2:
    li t0, 1
    sd t0, 0(a4)
3:
    ld s0, 0(sp)
    ld s1, 8(sp)
    ld s2, 16(sp)
    ld s3, 24(sp)
    ld s4, 32(sp)
    ld s5, 40(sp)
    ld s6, 48(sp)
    ld s7, 56(sp)
    ld s8, 64(sp)
    ld s9, 72(sp)
    ld s10, 80(sp)
    ld s11, 88(sp)
    addi sp, sp, 96
    ret
