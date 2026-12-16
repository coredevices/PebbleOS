/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! What the RISC-V arch needs from the QEMU rv32 CPU.

#include <pbl/devicetree/regs.h>

//! CLINT registers of the first hart: its software interrupt, and the timer, in 64 bits.
#define RISCV_CPU_CLINT_MSIP     (PBL_DT_REG_CLINT + 0x0U)
#define RISCV_CPU_CLINT_MTIMECMP (PBL_DT_REG_CLINT + 0x4000U)
#define RISCV_CPU_CLINT_MTIME    (PBL_DT_REG_CLINT + 0xbff8U)

#ifdef __ASSEMBLER__

// clang-format off
// Clears the switch, with reg as scratch
.macro riscv_cpu_switch_clear reg
  li \reg, RISCV_CPU_CLINT_MSIP
  sw zero, 0(\reg)
.endm
// clang-format on

#else

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

#include <pbl_arch_mmio.h>

// The software interrupt of the hart switches threads
static PBL_ALWAYS_INLINE void riscv_cpu_switch_raise(void) {
  arch_writel(1U, RISCV_CPU_CLINT_MSIP);
}

static PBL_ALWAYS_INLINE bool riscv_cpu_switch_pending(void) {
  return (arch_readl(RISCV_CPU_CLINT_MSIP) & 1U) != 0U;
}

// The timer follows real time, which mcycle does not
static PBL_ALWAYS_INLINE uint32_t riscv_cpu_cycle_get(void) {
  return arch_readl(RISCV_CPU_CLINT_MTIME);
}

static PBL_ALWAYS_INLINE void riscv_cpu_init(void) {
}

#endif
