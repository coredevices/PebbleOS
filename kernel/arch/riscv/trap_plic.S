/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_arch_csr.h>

#include "riscv.h"

#if defined(CONFIG_RISCV_HW_STACKING) || defined(CONFIG_RISCV_ISA_RV32E)
#error "The trap entry is for RV32I cores that stack nothing themselves"
#endif

// clang-format off
.macro frame_op op
    \op ra, 0(sp)
    \op t0, 4(sp)
    \op t1, 8(sp)
    \op t2, 12(sp)
    \op t3, 16(sp)
    \op t4, 20(sp)
    \op t5, 24(sp)
    \op t6, 28(sp)
    \op a0, 32(sp)
    \op a1, 36(sp)
    \op a2, 40(sp)
    \op a3, 44(sp)
    \op a4, 48(sp)
    \op a5, 52(sp)
    \op a6, 56(sp)
    \op a7, 60(sp)
.endm

.macro callee_op op
    \op s0, 0(sp)
    \op s1, 4(sp)
    \op s2, 8(sp)
    \op s3, 12(sp)
    \op s4, 16(sp)
    \op s5, 20(sp)
    \op s6, 24(sp)
    \op s7, 28(sp)
    \op s8, 32(sp)
    \op s9, 36(sp)
    \op s10, 40(sp)
    \op s11, 44(sp)
.endm
// clang-format on

/*
 * Every trap enters here, and stacks the caller-saved registers where sp pointed. Handlers run
 * with interrupts masked, so a trap only ever interrupts a thread: mepc needs no stacking, and
 * mret unmasks. Anything but an interrupt is a fault, told apart before sp is used, which a
 * fault may have left pointing anywhere: t0 waits in mscratch meanwhile.
 */
    .section .text.arch_riscv_trap, "ax"
    .balign 4
    .global arch_riscv_trap
arch_riscv_trap:
    csrw mscratch, t0
    csrr t0, mcause
    bgez t0, prv_fault
    csrr t0, mscratch
    addi sp, sp, -RISCV_FRAME_SIZE
    frame_op sw
    csrr t0, mcause
    slli t0, t0, 1
    srli t0, t0, 1
    li t1, ARCH_IRQ_CODE_MSI
    beq t0, t1, prv_switch

    /* On the ISR stack, keeping the sp and pc of the thread */
    la t1, arch_riscv_isr_nesting
    li t2, 1
    sw t2, 0(t1)
    mv a1, sp
    la sp, _estack
    addi sp, sp, -RISCV_ISR_LINK_SIZE
    sw a1, 0(sp)
    csrr t1, mepc
    sw t1, 4(sp)

    mv a0, t0
    call arch_riscv_irq_dispatch

    lw sp, 0(sp)
    la t1, arch_riscv_isr_nesting
    sw zero, 0(t1)
prv_return:
    frame_op lw
    addi sp, sp, RISCV_FRAME_SIZE
    mret

/*
 * Thread switch, on the software interrupt: s0-s11 and mepc go below the frame, which is all of
 * the thread's context. Every thread resumes in machine mode with interrupts unmasked.
 */
prv_switch:
    riscv_cpu_switch_clear t0
    la t0, arch_riscv_started
    lw t1, 0(t0)
    beqz t1, 2f
    addi sp, sp, -RISCV_CALLEE_SIZE
    callee_op sw
    csrr t1, mepc
    sw t1, 48(sp)
    la t0, pbl_cur
    lw t1, 0(t0)
    sw sp, 0(t1)
    j 3f
2:
    /* The first switch drops what booted the kernel */
    li t1, 1
    sw t1, 0(t0)
3:
    la t2, sched_next
    lw t2, 0(t2)
    la t0, pbl_cur
    sw t2, 0(t0)
    lw sp, 0(t2)
    callee_op lw
    lw t0, 48(sp)
    csrw mepc, t0
    li t0, ARCH_MSTATUS_MPP_M | ARCH_MSTATUS_MPIE
    csrs mstatus, t0
    addi sp, sp, RISCV_CALLEE_SIZE
    j prv_return

prv_fault:
    csrr a0, mcause
    csrr a1, mepc
    csrr a2, mtval
    mv a3, ra
    la sp, _estack
    tail arch_riscv_fault

/* Where the core starts: the first instruction of the image */
    .section .text.arch_riscv_reset, "ax"
    .global arch_riscv_reset
arch_riscv_reset:
    csrci mstatus, ARCH_MSTATUS_MIE
    csrw mie, zero
    la sp, _estack
    la t0, arch_riscv_trap
    csrw mtvec, t0
    tail kernel_prep_c
