/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/devicetree/regs.h>

#include <riscv_cpu.h>

#ifdef CONFIG_RISCV_CLIC

//! Line the CPU raises to switch threads, at the first level above the threads'.
#define RISCV_SWITCH_IRQ RISCV_CPU_SWITCH_IRQ

//! CLIC registers, one word per line: pending, enable, attributes and control, a byte each.
#define CLICINT(n)      (PBL_DT_REG_CLIC + 0x1000U + ((uint32_t)(n) * 4U))
#define CLICINT_IP      (1U << 0)
#define CLICINT_IE      (1U << 8)
#define CLICINT_CTL_POS 24U

//! What a switched-out thread keeps below the frame the core stacked.
#define RISCV_CALLEE_SIZE 16

#define RISCV_STACK_ALIGN 8

#else

//! PLIC registers: a priority per source, an enable bit per source, and the threshold and the
//! claim of the context of the hart in machine mode, the first one.
#define PLIC_PRIORITY(n)  (PBL_DT_REG_PLIC + ((uint32_t)(n) * 4U))
#define PLIC_ENABLE(n)    (PBL_DT_REG_PLIC + 0x2000U + (((uint32_t)(n) / 32U) * 4U))
#define PLIC_THRESHOLD    (PBL_DT_REG_PLIC + 0x200000U)
#define PLIC_CLAIM        (PBL_DT_REG_PLIC + 0x200004U)

//! The caller-saved registers the trap entry stacks: ra, t0-t6 and a0-a7.
#define RISCV_FRAME_SIZE  64

//! What a switched-out thread keeps below that frame: s0-s11 and mepc, padded to keep the stack
//! aligned on 16.
#define RISCV_CALLEE_SIZE 64

#define RISCV_STACK_ALIGN 16

#endif

//! What an interrupt keeps on the ISR stack: the sp, then the pc, of what it interrupted.
#define RISCV_ISR_LINK_SIZE 16

#ifndef __ASSEMBLER__

#include <stdint.h>

extern uint32_t arch_riscv_started;

#ifdef CONFIG_RISCV_HW_STACKING

//! Frame the core stacks on an interrupt, lowest address first. Bit 0 of mepc tells that the core
//! moved sp 4 bytes further down first, to keep the frame 8-byte aligned.
struct arch_riscv_irq_frame {
  uint32_t ra;
  uint32_t t2;
  uint32_t t1;
  uint32_t t0;
  uint32_t a5;
  uint32_t a4;
  uint32_t a3;
  uint32_t a2;
  uint32_t a1;
  uint32_t a0;
  uint32_t mcause;
  uint32_t mepc;
};

//! Context of a switched-out thread, with the mepc and mcause it returns with.
struct arch_riscv_context {
  uint32_t s0;
  uint32_t s1;
  uint32_t mepc;
  uint32_t mcause;
  struct arch_riscv_irq_frame frame;
};

#else

//! Frame the trap entry stacks, lowest address first.
struct arch_riscv_irq_frame {
  uint32_t ra;
  uint32_t t[7];
  uint32_t a0;
  uint32_t a[7];
};

static_assert(sizeof(struct arch_riscv_irq_frame) == RISCV_FRAME_SIZE);

//! Context of a switched-out thread, with the mepc it returns to.
struct arch_riscv_context {
  uint32_t s[12];
  uint32_t mepc;
  uint32_t reserved[3];
  struct arch_riscv_irq_frame frame;
};

#endif

static_assert(sizeof(struct arch_riscv_context) - sizeof(struct arch_riscv_irq_frame) ==
              RISCV_CALLEE_SIZE);

#endif
