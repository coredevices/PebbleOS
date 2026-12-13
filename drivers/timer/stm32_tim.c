/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/stm32_tim.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_tim.h>

static inline uint32_t prv_getreg(const struct pbl_timer_stm32_tim *tim, uint32_t offset) {
  return pbl_readl(tim->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_stm32_tim *tim, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, tim->base + offset);
}

static const struct pbl_timer_stm32_tim *prv_ce_tim(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_stm32_tim_ce, ce)->tim;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  const struct pbl_timer_stm32_tim *tim =
      PBL_CONTAINER_OF(cs, const struct pbl_timer_stm32_tim_cs, cs)->tim;

  return prv_getreg(tim, STM32_TIM_CNT_OFFSET);
}

static uint32_t prv_elapsed(const struct pbl_timer_stm32_tim *tim, uint32_t since) {
  return prv_getreg(tim, STM32_TIM_CNT_OFFSET) - since;
}

// The compare match is only taken when the counter reaches the value: one passed before it was
// written is raised by software
static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_stm32_tim *tim = prv_ce_tim(ce);
  struct pbl_timer_stm32_tim_state *state = tim->state;

  state->start = prv_getreg(tim, STM32_TIM_CNT_OFFSET);
  state->delta = delta;
  prv_putreg(tim, STM32_TIM_CCR1_OFFSET, state->start + delta);
  state->forced = prv_elapsed(tim, state->start) >= delta;
  atomic_store(&state->armed, true);

  if (state->forced) {
    prv_putreg(tim, STM32_TIM_EGR_OFFSET, TIM_EGR_CC1G);
  }
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  atomic_store(&prv_ce_tim(ce)->state->armed, false);
}

const struct pbl_clocksource_ops pbl_timer_stm32_tim_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_stm32_tim_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_stm32_tim_isr(const struct pbl_timer_stm32_tim *tim) {
  struct pbl_timer_stm32_tim_state *state = tim->state;

  if ((prv_getreg(tim, STM32_TIM_SR_OFFSET) & TIM_SR_CC1IF) == 0U) {
    return;
  }

  prv_putreg(tim, STM32_TIM_SR_OFFSET, ~TIM_SR_CC1IF);
  // Flush the write so the interrupt does not fire again on return
  (void)prv_getreg(tim, STM32_TIM_SR_OFFSET);

  // A match the counter has not reached yet is that of an earlier compare value
  if (!atomic_load(&state->armed) ||
      (!state->forced && prv_elapsed(tim, state->start) < state->delta)) {
    return;
  }

  atomic_store(&state->armed, false);
  pbl_clockevent_handler(tim->ce);
}

// The clock source and the clock event device share the timer
static int prv_start(const struct pbl_timer_stm32_tim *tim) {
  struct pbl_timer_stm32_tim_state *state = tim->state;
  int ret;

  if (state->started) {
    return 0;
  }

  ret = pbl_clk_enable(&tim->clk);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_get_rate(&tim->clk, &state->rate_mhz);
  if (ret != 0) {
    return ret;
  }

  // Free running over the whole counter, undivided: only TIM2 and TIM5 count 32 bits
  prv_putreg(tim, STM32_TIM_CR1_OFFSET, 0U);
  prv_putreg(tim, STM32_TIM_DIER_OFFSET, 0U);
  prv_putreg(tim, STM32_TIM_ARR_OFFSET, UINT32_MAX);
  if (prv_getreg(tim, STM32_TIM_ARR_OFFSET) != UINT32_MAX) {
    return -ENOTSUP;
  }
  prv_putreg(tim, STM32_TIM_PSC_OFFSET, 0U);
  prv_putreg(tim, STM32_TIM_EGR_OFFSET, TIM_EGR_UG);
  prv_putreg(tim, STM32_TIM_SR_OFFSET, 0U);
  prv_putreg(tim, STM32_TIM_DIER_OFFSET, TIM_DIER_CC1IE);
  prv_putreg(tim, STM32_TIM_CR1_OFFSET, TIM_CR1_CEN);
  pbl_irq_enable(tim->irq);
  state->started = true;

  return 0;
}

int pbl_timer_stm32_tim_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_stm32_tim *tim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_stm32_tim_cs, cs.dev)->tim;
  int ret;

  ret = prv_start(tim);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_mhz(tim->cs, tim->state->rate_mhz);

  return 0;
}

int pbl_timer_stm32_tim_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_stm32_tim *tim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_stm32_tim_ce, ce.dev)->tim;
  int ret;

  ret = prv_start(tim);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(tim->ce, (uint32_t)(tim->state->rate_mhz / 1000U));

  return 0;
}

#include PBL_DT_INSTANCES(st_stm32_timer)
