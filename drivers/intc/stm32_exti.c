/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/intc/stm32_exti.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

// The registers of a line: on the STM32H7, the mask and pending ones are those of the core
// running the code
#ifdef CONFIG_DT_HAS_ST_STM32H7_EXTI_ENABLED
#include <hardware/stm32h7_exti.h>

#define EXTI_RTSR(line)  STM32H7_EXTI_RTSR_OFFSET(line)
#define EXTI_FTSR(line)  STM32H7_EXTI_FTSR_OFFSET(line)
#define EXTI_SWIER(line) STM32H7_EXTI_SWIER_OFFSET(line)
#define EXTI_IMR(line)   STM32H7_EXTI_CORE_IMR_OFFSET(line)
#define EXTI_PR(line)    STM32H7_EXTI_CORE_PR_OFFSET(line)
#elif defined(CONFIG_DT_HAS_GD_GD32E507_EXTI_ENABLED)
#include <hardware/gd32_exti.h>

#define EXTI_RTSR(line)  GD32_EXTI_RTEN_OFFSET
#define EXTI_FTSR(line)  GD32_EXTI_FTEN_OFFSET
#define EXTI_SWIER(line) GD32_EXTI_SWIEV_OFFSET
#define EXTI_IMR(line)   GD32_EXTI_INTEN_OFFSET
#define EXTI_PR(line)    GD32_EXTI_PD_OFFSET
#elif defined(CONFIG_DT_HAS_ST_STM32L5_EXTI_ENABLED)
#include <hardware/stm32l5_exti.h>

// Rising and falling edges are pending apart
#define EXTI_RTSR(line)  STM32L5_EXTI_RTSR_OFFSET(line)
#define EXTI_FTSR(line)  STM32L5_EXTI_FTSR_OFFSET(line)
#define EXTI_SWIER(line) STM32L5_EXTI_SWIER_OFFSET(line)
#define EXTI_IMR(line)   STM32L5_EXTI_IMR_OFFSET(line)
#define EXTI_PR(line)    STM32L5_EXTI_RPR_OFFSET(line)
#define EXTI_FPR(line)   STM32L5_EXTI_FPR_OFFSET(line)
#else
// The STM32F4 has the first bank of the STM32G4
#include <hardware/stm32g4_exti.h>

#define EXTI_RTSR(line)  STM32G4_EXTI_RTSR_OFFSET(line)
#define EXTI_FTSR(line)  STM32G4_EXTI_FTSR_OFFSET(line)
#define EXTI_SWIER(line) STM32G4_EXTI_SWIER_OFFSET(line)
#define EXTI_IMR(line)   STM32G4_EXTI_IMR_OFFSET(line)
#define EXTI_PR(line)    STM32G4_EXTI_PR_OFFSET(line)
#endif

// Other cores share the registers on some SoCs: their hardware spinlock takes them, and locks
// interrupts, which alone protect them otherwise
static int prv_lock(const struct pbl_intc_stm32_exti *exti) {
#ifdef CONFIG_HWSPINLOCK
  return pbl_hwspinlock_lock(&exti->hwlock);
#else
  (void)exti;
  pbl_irq_lock();

  return 0;
#endif
}

static void prv_unlock(const struct pbl_intc_stm32_exti *exti) {
#ifdef CONFIG_HWSPINLOCK
  pbl_hwspinlock_unlock(&exti->hwlock);
#else
  (void)exti;
  pbl_irq_unlock();
#endif
}

static const struct pbl_intc_stm32_exti *prv_exti(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_intc_stm32_exti, intc);
}

#if defined(CONFIG_DT_HAS_ST_STM32H7_EXTI_ENABLED) && defined(CONFIG_HWSPINLOCK)
// Only meaningful for configurable lines: direct ones come out of reset unmasked, for a core that
// may never run. The cores that share the lines take their lock.
static bool prv_other_core(const struct pbl_intc_stm32_exti *exti, uint32_t line) {
  if (exti->hwlock.ctrl == nullptr) {
    return false;
  }

  return (pbl_readl(exti->base + STM32H7_EXTI_OTHER_IMR_OFFSET(line)) & PBL_BIT(line % 32U)) != 0U;
}
#else
// A single core takes every line
static bool prv_other_core(const struct pbl_intc_stm32_exti *exti, uint32_t line) {
  return false;
}
#endif

// The pending lines of the bank of a line
static uint32_t prv_pending(const struct pbl_intc_stm32_exti *exti, uint32_t line) {
  uint32_t pending = pbl_readl(exti->base + EXTI_PR(line));

#ifdef EXTI_FPR
  pending |= pbl_readl(exti->base + EXTI_FPR(line));
#endif

  return pending;
}

static void prv_ack(const struct pbl_intc_stm32_exti *exti, uint32_t line, uint32_t bits) {
  pbl_writel(bits, exti->base + EXTI_PR(line));
#ifdef EXTI_FPR
  pbl_writel(bits, exti->base + EXTI_FPR(line));
#endif
}

// The interrupt of the NVIC a requested line raises, which only a line with a slot can be
static pbl_irq_t prv_parent(const struct pbl_intc_stm32_exti *exti, uint32_t hwirq) {
  return exti->parents[exti->intc.slots[hwirq]];
}

static void prv_set(uint32_t *mask, uint32_t line, bool set) {
  if (set) {
    mask[line / 32U] |= PBL_BIT(line % 32U);
  } else {
    mask[line / 32U] &= ~PBL_BIT(line % 32U);
  }
}

static bool prv_is_direct(const struct pbl_intc_stm32_exti *exti, uint32_t line) {
  return (exti->state->direct[line / 32U] & PBL_BIT(line % 32U)) != 0U;
}

static int prv_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_intc_stm32_exti *exti = prv_exti(intc);
  struct pbl_intc_stm32_exti_state *st = exti->state;
  uint32_t bit = PBL_BIT(hwirq % 32U);
  bool direct = type == PBL_IRQ_TYPE_LEVEL_HIGH;
  int ret;

  if (type == PBL_IRQ_TYPE_LEVEL_LOW) {
    return -ENOTSUP;
  }

  ret = prv_lock(exti);
  if (ret != 0) {
    return ret;
  }

  if (!direct && prv_other_core(exti, hwirq)) {
    ret = -EBUSY;
  } else if (!direct) {
    pbl_modifyl(bit, (type & PBL_IRQ_TYPE_EDGE_RISING) != 0U ? bit : 0U,
                exti->base + EXTI_RTSR(hwirq));
    pbl_modifyl(bit, (type & PBL_IRQ_TYPE_EDGE_FALLING) != 0U ? bit : 0U,
                exti->base + EXTI_FTSR(hwirq));
    prv_ack(exti, hwirq, bit);
  }
  prv_unlock(exti);

  if (ret != 0) {
    return ret;
  }

  prv_set(st->direct, hwirq, direct);
  prv_set(st->disabled, hwirq, true);
  prv_set(st->missed, hwirq, false);

  return 0;
}

// The other core may have taken the line since it was configured
static int prv_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_intc_stm32_exti *exti = prv_exti(intc);
  struct pbl_intc_stm32_exti_state *st = exti->state;
  uint32_t bit = PBL_BIT(hwirq % 32U);
  int ret;

  ret = prv_lock(exti);
  if (ret != 0) {
    return ret;
  }

  if (!prv_is_direct(exti, hwirq) && prv_other_core(exti, hwirq)) {
    ret = -EBUSY;
  } else {
    pbl_modifyl(0U, bit, exti->base + EXTI_IMR(hwirq));
  }
  prv_unlock(exti);

  if (ret != 0) {
    return ret;
  }

  prv_set(st->disabled, hwirq, false);
  pbl_irq_enable(prv_parent(exti, hwirq));

  if ((st->missed[hwirq / 32U] & bit) != 0U) {
    prv_set(st->missed, hwirq, false);
    pbl_writel(bit, exti->base + EXTI_SWIER(hwirq));
  }

  return 0;
}

// A configurable line stays unmasked, not to lose an edge. The interrupt of the NVIC stays
// enabled, for the other lines raising it.
static int prv_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_intc_stm32_exti *exti = prv_exti(intc);

  prv_set(exti->state->disabled, hwirq, true);
  if (prv_is_direct(exti, hwirq)) {
    pbl_modifyl(PBL_BIT(hwirq % 32U), 0U, exti->base + EXTI_IMR(hwirq));
  }

  return 0;
}

static void prv_free(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_intc_stm32_exti *exti = prv_exti(intc);

  pbl_modifyl(PBL_BIT(hwirq % 32U), 0U, exti->base + EXTI_IMR(hwirq));
  prv_set(exti->state->disabled, hwirq, false);
  prv_set(exti->state->missed, hwirq, false);
}

// A direct line passes the interrupt of its peripheral through, raised at the NVIC; a configurable
// one takes a software edge
static int prv_trigger(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_intc_stm32_exti *exti = prv_exti(intc);

  if (prv_is_direct(exti, hwirq)) {
    pbl_irq_set_pending(prv_parent(exti, hwirq));
  } else {
    pbl_writel(PBL_BIT(hwirq % 32U), exti->base + EXTI_SWIER(hwirq));
  }

  return 0;
}

// A direct line follows its peripheral, which keeps its own pending state
static int prv_clear_pending(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_intc_stm32_exti *exti = prv_exti(intc);

  if (prv_is_direct(exti, hwirq)) {
    return -ENOTSUP;
  }

  prv_ack(exti, hwirq, PBL_BIT(hwirq % 32U));
  prv_set(exti->state->missed, hwirq, false);

  return 0;
}

const struct pbl_intc_ops pbl_intc_stm32_exti_ops = {
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .free = prv_free,
  .trigger = prv_trigger,
  .clear_pending = prv_clear_pending,
};

void pbl_intc_stm32_exti_isr(const struct pbl_intc_stm32_exti_parent *parent) {
  const struct pbl_intc_stm32_exti *exti = parent->exti;
  struct pbl_intc_stm32_exti_state *st = exti->state;

  for (uint32_t word = 0U; word < PBL_INTC_STM32_EXTI_WORDS; word++) {
    uint32_t lines = parent->lines[word];
    uint32_t line = word * 32U;
    uint32_t pending;
    uint32_t missed;

    if (lines == 0U) {
      continue;
    }

    pending = prv_pending(exti, line) & pbl_readl(exti->base + EXTI_IMR(line)) & lines &
              ~st->direct[word];
    if (pending != 0U) {
      prv_ack(exti, line, pending);
    }

    // Kept for the line to be enabled again, masked meanwhile
    missed = pending & st->disabled[word];
    if (missed != 0U) {
      pbl_modifyl(missed, 0U, exti->base + EXTI_IMR(line));
      st->missed[word] |= missed;
      pending &= ~missed;
    }

    pending |= lines & st->direct[word] & ~st->disabled[word];
    while (pending != 0U) {
      pbl_intc_dispatch(&exti->intc, line + (uint32_t)PBL_CTZ(pending));
      pending &= pending - 1U;
    }
  }
}

#include PBL_DT_INSTANCES(stm32_exti)
