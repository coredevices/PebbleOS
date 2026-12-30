/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/compiler.h>

#ifdef CONFIG_RISCV_WFI_NEEDS_MIE
//! Unmasks for the wfi; the interrupt that ends it stays pending until the caller unmasks.
void arch_riscv_idle(void);

static PBL_ALWAYS_INLINE void arch_cpu_idle(void) {
  __asm volatile("fence rw, rw" ::: "memory");
  arch_riscv_idle();
}
#else
static PBL_ALWAYS_INLINE void arch_cpu_idle(void) {
  __asm volatile("fence rw, rw\n\twfi" ::: "memory");
}
#endif
