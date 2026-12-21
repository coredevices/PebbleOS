/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! What the RISC-V arch needs from a Nordic VPR.

#include <nordic_vpr_csr.h>

//! VEVIF task that switches threads, the last one, and the CLIC line it drives.
#define RISCV_CPU_SWITCH_IRQ 22

#ifdef __ASSEMBLER__

// clang-format off
// Clears the switch, with reg as scratch
.macro riscv_cpu_switch_clear reg
  li \reg, (1 << RISCV_CPU_SWITCH_IRQ)
  csrc NORDIC_VPR_CSR_TASKS, \reg
.endm
// clang-format on

#else

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

#include <pbl_arch_csr.h>

static PBL_ALWAYS_INLINE void riscv_cpu_switch_raise(void) {
  arch_csr_set(NORDIC_VPR_CSR_TASKS, 1UL << RISCV_CPU_SWITCH_IRQ);
}

static PBL_ALWAYS_INLINE bool riscv_cpu_switch_pending(void) {
  return (arch_csr_read(NORDIC_VPR_CSR_TASKS) & (1UL << RISCV_CPU_SWITCH_IRQ)) != 0U;
}

// mcycle does not count: VTIM counts the cycles down instead
static PBL_ALWAYS_INLINE uint32_t riscv_cpu_cycle_get(void) {
  return ~(uint32_t)arch_csr_read(NORDIC_VPR_CSR_CNT);
}

//! Enables the VEVIF and VTIM CSRs, and starts VTIM counting cycles.
void riscv_cpu_init(void);

#endif
