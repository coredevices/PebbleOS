/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdatomic.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/stm32_lptim.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_lptim.h>

// A few cycles of the counter clock
#define SYNC_TIMEOUT_US 1000U

#define CMP_LATENCY PBL_TIMER_STM32_LPTIM__CMP_LATENCY

/*
 * Clearing a flag outside the interrupt handler, or one whose interrupt is disabled, may leave
 * the interrupt line stuck active (errata of the STM32H7). Only the compare match interrupt is
 * enabled, and only its handler clears it: CMPOK is never cleared, and a compare value is written
 * once the counter moved on far enough for the one before to be taken.
 */

static inline uint32_t prv_getreg(const struct pbl_timer_stm32_lptim *lptim, uint32_t offset) {
  return pbl_readl(lptim->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_stm32_lptim *lptim, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, lptim->base + offset);
}

static const struct pbl_timer_stm32_lptim *prv_ce_lptim(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_stm32_lptim_ce, ce)->lptim;
}

// The counter runs on the low-power clock: read until two reads agree
static uint32_t prv_counter(const struct pbl_timer_stm32_lptim *lptim) {
  uint32_t cnt;
  uint32_t prev;

  cnt = prv_getreg(lptim, STM32_LPTIM_CNT_OFFSET);
  do {
    prev = cnt;
    cnt = prv_getreg(lptim, STM32_LPTIM_CNT_OFFSET);
  } while (cnt != prev);

  return cnt;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  return prv_counter(PBL_CONTAINER_OF(cs, const struct pbl_timer_stm32_lptim_cs, cs)->lptim);
}

static uint32_t prv_elapsed(const struct pbl_timer_stm32_lptim *lptim, uint32_t since) {
  return (prv_counter(lptim) - since) & LPTIM_CNT_MASK;
}

// The compare match holds while the counter is at or past the compare value: one past the top
// of the counter would match until it wraps. An event due later is raised at the top, for the
// kernel to program what is left.
static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_stm32_lptim *lptim = prv_ce_lptim(ce);
  struct pbl_timer_stm32_lptim_state *state = lptim->state;

  if (state->cmp_written) {
    (void)PBL_POLL_BUSY_US(prv_elapsed(lptim, state->cmp_at) >= CMP_LATENCY, 1U, SYNC_TIMEOUT_US);
  }

  state->start = prv_counter(lptim);
  state->delta = PBL_MIN(delta, LPTIM_CNT_MASK - state->start);
  prv_putreg(lptim, STM32_LPTIM_CMP_OFFSET, state->start + state->delta);
  state->cmp_at = prv_counter(lptim);
  state->cmp_written = true;
  state->forced = ((state->cmp_at - state->start) & LPTIM_CNT_MASK) + CMP_LATENCY >= state->delta;
  atomic_store(&state->armed, true);

  if (state->forced) {
    (void)pbl_intc_trigger(&lptim->irq);
  }
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  atomic_store(&prv_ce_lptim(ce)->state->armed, false);
}

const struct pbl_clocksource_ops pbl_timer_stm32_lptim_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_stm32_lptim_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

static void prv_isr(void *arg) {
  const struct pbl_timer_stm32_lptim *lptim = arg;
  struct pbl_timer_stm32_lptim_state *state = lptim->state;

  if ((prv_getreg(lptim, STM32_LPTIM_ISR_OFFSET) & LPTIM_ISR_CMPM) != 0U) {
    prv_putreg(lptim, STM32_LPTIM_ICR_OFFSET, LPTIM_ISR_CMPM);
  }

  // A match the counter has not reached yet is that of an earlier compare value
  if (!atomic_load(&state->armed) ||
      (!state->forced && prv_elapsed(lptim, state->start) < state->delta)) {
    return;
  }

  atomic_store(&state->armed, false);
  pbl_clockevent_handler(lptim->ce);
}

// Stopped for good, as only a reset stops it safely: its interrupt would stay raised and keep the
// system out of Stop, should this core stop before the other
void pbl_timer_stm32_lptim_sys_off(enum pbl_sys_off_mode mode, void *user_data) {
  const struct pbl_timer_stm32_lptim *lptim = user_data;

  (void)pbl_intc_disable(&lptim->irq);
  (void)pbl_reset_reset(&lptim->rst);
}

// The clock source and the clock event device share the timer.
static int prv_start(const struct pbl_timer_stm32_lptim *lptim) {
  struct pbl_timer_stm32_lptim_state *state = lptim->state;
  int ret;

  if (state->started) {
    return 0;
  }

  ret = pbl_clk_enable(&lptim->clk);
  if (ret != 0) {
    return ret;
  }
  // From its reset state, which a core started again without the system does not find it in:
  // disabling it instead may leave its interrupt stuck
  ret = pbl_reset_reset(&lptim->rst);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_get_rate(&lptim->clk, &state->rate_mhz);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_intc_request(&lptim->irq, prv_isr, (void *)lptim);
  if (ret != 0) {
    return ret;
  }

  // Free running over the whole counter, undivided; the interrupt is only set while disabled
  prv_putreg(lptim, STM32_LPTIM_CFGR_OFFSET, 0U);
  prv_putreg(lptim, STM32_LPTIM_IER_OFFSET, LPTIM_ISR_CMPM);
  prv_putreg(lptim, STM32_LPTIM_CR_OFFSET, LPTIM_CR_ENABLE);
  prv_putreg(lptim, STM32_LPTIM_ARR_OFFSET, LPTIM_CNT_MASK);
  ret = PBL_POLL_BUSY_US((prv_getreg(lptim, STM32_LPTIM_ISR_OFFSET) & LPTIM_ISR_ARROK) != 0U, 1U,
                         SYNC_TIMEOUT_US);
  if (ret != 0) {
    (void)pbl_intc_free(&lptim->irq);
    return ret;
  }
  prv_putreg(lptim, STM32_LPTIM_CR_OFFSET, LPTIM_CR_ENABLE | LPTIM_CR_CNTSTRT);
  // Passes the interrupt through, and wakes this core from Stop
  ret = pbl_intc_enable(&lptim->irq);
  if (ret != 0) {
    (void)pbl_intc_free(&lptim->irq);
    return ret;
  }
  state->started = true;

  return 0;
}

int pbl_timer_stm32_lptim_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_stm32_lptim *lptim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_stm32_lptim_cs, cs.dev)->lptim;
  int ret;

  ret = prv_start(lptim);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_mhz(lptim->cs, lptim->state->rate_mhz);

  return 0;
}

int pbl_timer_stm32_lptim_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_stm32_lptim *lptim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_stm32_lptim_ce, ce.dev)->lptim;
  int ret;

  ret = prv_start(lptim);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(lptim->ce, (uint32_t)(lptim->state->rate_mhz / 1000U));

  return 0;
}

#include PBL_DT_INSTANCES(st_stm32_lptimer_timer)
