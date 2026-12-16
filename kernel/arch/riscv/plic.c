/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "riscv.h"

#include <stdint.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/section.h>
#include <pbl/util/listify.h>

#include <kernel.h>
#include <pbl_arch_csr.h>
#include <pbl_arch_mmio.h>

PBL_ITERABLE_SECTION_DECLARE(const struct arch_irq_prio, irq_prio);

static pbl_irq_t s_irq;

void arch_irq_spurious(void);
void arch_irq_spurious(void) {
  pbl_panic("unhandled IRQ %u", (unsigned int)s_irq);
}

#define ARCH_HANDLER_DECLARE(n) PBL_WEAK PBL_ALIAS("arch_irq_spurious") void pbl_isr_##n(void);
PBL_LISTIFY(CONFIG_NUM_IRQS, ARCH_HANDLER_DECLARE)

static void (*const s_irq_table[])(void) = {
#define ARCH_HANDLER_ENTRY(n) pbl_isr_##n,
  PBL_LISTIFY(CONFIG_NUM_IRQS, ARCH_HANDLER_ENTRY)
};

static void prv_handle(pbl_irq_t irq) {
  s_irq = irq;
  if (irq >= CONFIG_NUM_IRQS) {
    arch_irq_spurious();
  }
  s_irq_table[irq]();
}

// A PLIC ignores the completion of a source that is not enabled, which would stay claimed
static void prv_complete(uint32_t irq) {
  uint32_t enabled = arch_readl(PLIC_ENABLE(irq));
  uint32_t bit = 1U << (irq % 32U);

  if ((enabled & bit) == 0U) {
    arch_writel(enabled | bit, PLIC_ENABLE(irq));
    arch_writel(irq, PLIC_CLAIM);
    arch_writel(enabled, PLIC_ENABLE(irq));
    return;
  }
  arch_writel(irq, PLIC_CLAIM);
}

// Called by the trap entry, on the ISR stack, with the code of the interrupt in mcause
void arch_riscv_irq_dispatch(uint32_t code);
PBL_USED void arch_riscv_irq_dispatch(uint32_t code) {
  if (code == ARCH_IRQ_CODE_MTI) {
    prv_handle(ARCH_IRQ_MTIMER);
    return;
  }

  // Every source that is pending, the most urgent first
  for (;;) {
    uint32_t irq = arch_readl(PLIC_CLAIM);

    if (irq == 0U) {
      return;
    }
    prv_handle((pbl_irq_t)irq);
    prv_complete(irq);
  }
}

void pbl_irq_init(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct arch_irq_prio, irq_prio, p) {
    if (p->irq != ARCH_IRQ_MTIMER) {
      arch_writel(ARCH_IRQ_LEVELS - 1U - p->prio, PLIC_PRIORITY(p->irq));
    }
  }
  arch_writel(0U, PLIC_THRESHOLD);

  arch_csr_set(ARCH_CSR_MIE, (1U << ARCH_IRQ_CODE_MSI) | (1U << ARCH_IRQ_CODE_MEI));
}

void pbl_irq_enable(pbl_irq_t irq) {
  if (irq == ARCH_IRQ_MTIMER) {
    arch_csr_set(ARCH_CSR_MIE, 1U << ARCH_IRQ_CODE_MTI);
    return;
  }

  unsigned int key = arch_irq_lock();

  arch_writel(arch_readl(PLIC_ENABLE(irq)) | (1U << (irq % 32U)), PLIC_ENABLE(irq));
  arch_irq_unlock(key);
}

void pbl_irq_disable(pbl_irq_t irq) {
  if (irq == ARCH_IRQ_MTIMER) {
    arch_csr_clear(ARCH_CSR_MIE, 1U << ARCH_IRQ_CODE_MTI);
    return;
  }

  unsigned int key = arch_irq_lock();

  arch_writel(arch_readl(PLIC_ENABLE(irq)) & ~(1U << (irq % 32U)), PLIC_ENABLE(irq));
  __asm volatile("fence io, io" ::: "memory");
  arch_irq_unlock(key);
}

bool pbl_irq_is_enabled(pbl_irq_t irq) {
  if (irq == ARCH_IRQ_MTIMER) {
    return (arch_csr_read(ARCH_CSR_MIE) & (1U << ARCH_IRQ_CODE_MTI)) != 0U;
  }

  return (arch_readl(PLIC_ENABLE(irq)) & (1U << (irq % 32U))) != 0U;
}

// A PLIC source is pending for as long as its device raises it, and for no other reason

void pbl_irq_set_pending(pbl_irq_t irq) {
  pbl_panic("IRQ %u cannot be set pending", (unsigned int)irq);
}

void pbl_irq_clear_pending(pbl_irq_t irq) {
  (void)irq;
}
