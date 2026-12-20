/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/compiler.h>

#include <pbl_arch_mmio.h>

#ifdef CONFIG_ARM_SYSTICK_CYCLE_COUNTER
#define ARCH_SYST_CSR           0xE000E010UL
#define ARCH_SYST_RVR           0xE000E014UL
#define ARCH_SYST_CVR           0xE000E018UL
#define ARCH_SYST_CSR_ENABLE    (1UL << 0)
#define ARCH_SYST_CSR_TICKINT   (1UL << 1)
#define ARCH_SYST_CSR_CLKSOURCE (1UL << 2)
#define ARCH_SYST_MAX           0x00FFFFFFUL
#define ARCH_ICSR               0xE000ED04UL
#define ARCH_ICSR_PENDSTSET     (1UL << 26)

//! Wraps of the SysTick counter, which its exception counts
extern volatile uint32_t arch_cycle_hi;

// SysTick counts down over 24 bits, extended by its wraps: a wrap whose exception is still
// pending counts too. Started on first use, as anything may wait before the kernel starts.
static PBL_ALWAYS_INLINE uint32_t arch_cycle_get_32(void) {
  uint32_t primask;
  uint32_t hi;
  uint32_t cvr;

  __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(primask)::"memory");
  if ((arch_readl(ARCH_SYST_CSR) & ARCH_SYST_CSR_ENABLE) == 0U) {
    arch_writel(ARCH_SYST_MAX, ARCH_SYST_RVR);
    arch_writel(0U, ARCH_SYST_CVR);
    arch_writel(ARCH_SYST_CSR_ENABLE | ARCH_SYST_CSR_TICKINT | ARCH_SYST_CSR_CLKSOURCE,
                ARCH_SYST_CSR);
  }
  hi = arch_cycle_hi;
  cvr = arch_readl(ARCH_SYST_CVR);
  if ((arch_readl(ARCH_ICSR) & ARCH_ICSR_PENDSTSET) != 0U) {
    hi++;
    cvr = arch_readl(ARCH_SYST_CVR);
  }
  __asm volatile("msr primask, %0" ::"r"(primask) : "memory");

  return (hi << 24) | (ARCH_SYST_MAX - cvr);
}
#else
#define ARCH_DEMCR              0xE000EDFCUL
#define ARCH_DEMCR_TRCENA       (1UL << 24)
#define ARCH_DWT_CTRL           0xE0001000UL
#define ARCH_DWT_CYCCNT         0xE0001004UL
#define ARCH_DWT_CTRL_CYCCNTENA (1UL << 0)

// Enabled on first use and re-enabled if a low power mode or a debugger turned it off, either
// the counter or the trace block it belongs to. Inline throughout: code running from RAM while
// the flash is unreadable counts cycles too.
static PBL_ALWAYS_INLINE uint32_t arch_cycle_get_32(void) {
  if ((arch_readl(ARCH_DEMCR) & ARCH_DEMCR_TRCENA) == 0U ||
      (arch_readl(ARCH_DWT_CTRL) & ARCH_DWT_CTRL_CYCCNTENA) == 0U) {
    arch_writel(arch_readl(ARCH_DEMCR) | ARCH_DEMCR_TRCENA, ARCH_DEMCR);
    arch_writel(arch_readl(ARCH_DWT_CTRL) | ARCH_DWT_CTRL_CYCCNTENA, ARCH_DWT_CTRL);
  }
  return arch_readl(ARCH_DWT_CYCCNT);
}
#endif // CONFIG_ARM_SYSTICK_CYCLE_COUNTER
