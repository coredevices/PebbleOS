/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/gd32_timer.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#define TIMER_CTL0_OFFSET     0x00U
#define TIMER_DMAINTEN_OFFSET 0x0cU
#define TIMER_INTF_OFFSET     0x10U
#define TIMER_SWEVG_OFFSET    0x14U
#define TIMER_CNT_OFFSET      0x24U
#define TIMER_PSC_OFFSET      0x28U
#define TIMER_CAR_OFFSET      0x2cU
#define TIMER_CH0CV_OFFSET    0x34U

#define TIMER_CTL0_CEN PBL_BIT(0)

#define TIMER_DMAINTEN_CH0IE PBL_BIT(1)

#define TIMER_INTF_CH0IF PBL_BIT(1)

#define TIMER_SWEVG_UPG  PBL_BIT(0)
#define TIMER_SWEVG_CH0G PBL_BIT(1)

static inline uint32_t prv_getreg(const struct pbl_timer_gd32_timer *tim, uint32_t offset) {
  return pbl_readl(tim->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_gd32_timer *tim, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, tim->base + offset);
}

static const struct pbl_timer_gd32_timer *prv_ce_tim(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_gd32_timer_ce, ce)->tim;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  const struct pbl_timer_gd32_timer *tim =
      PBL_CONTAINER_OF(cs, const struct pbl_timer_gd32_timer_cs, cs)->tim;

  return prv_getreg(tim, TIMER_CNT_OFFSET);
}

static uint32_t prv_elapsed(const struct pbl_timer_gd32_timer *tim, uint32_t since) {
  return prv_getreg(tim, TIMER_CNT_OFFSET) - since;
}

// The compare match is only taken when the counter reaches the value: one passed before it was
// written is raised by software
static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_gd32_timer *tim = prv_ce_tim(ce);
  struct pbl_timer_gd32_timer_state *state = tim->state;

  state->start = prv_getreg(tim, TIMER_CNT_OFFSET);
  state->delta = delta;
  prv_putreg(tim, TIMER_CH0CV_OFFSET, state->start + delta);
  state->forced = prv_elapsed(tim, state->start) >= delta;
  atomic_store(&state->armed, true);

  if (state->forced) {
    prv_putreg(tim, TIMER_SWEVG_OFFSET, TIMER_SWEVG_CH0G);
  }
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  atomic_store(&prv_ce_tim(ce)->state->armed, false);
}

const struct pbl_clocksource_ops pbl_timer_gd32_timer_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_gd32_timer_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_gd32_timer_isr(const struct pbl_timer_gd32_timer *tim) {
  struct pbl_timer_gd32_timer_state *state = tim->state;

  if ((prv_getreg(tim, TIMER_INTF_OFFSET) & TIMER_INTF_CH0IF) == 0U) {
    return;
  }

  prv_putreg(tim, TIMER_INTF_OFFSET, ~TIMER_INTF_CH0IF);
  // Flush the write so the interrupt does not fire again on return
  (void)prv_getreg(tim, TIMER_INTF_OFFSET);

  // A match the counter has not reached yet is that of an earlier compare value
  if (!atomic_load(&state->armed) ||
      (!state->forced && prv_elapsed(tim, state->start) < state->delta)) {
    return;
  }

  atomic_store(&state->armed, false);
  pbl_clockevent_handler(tim->ce);
}

// The clock source and the clock event device share the timer
static int prv_start(const struct pbl_timer_gd32_timer *tim) {
  struct pbl_timer_gd32_timer_state *state = tim->state;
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

  // Free running over the whole counter, undivided: not every timer counts 32 bits
  prv_putreg(tim, TIMER_CTL0_OFFSET, 0U);
  prv_putreg(tim, TIMER_DMAINTEN_OFFSET, 0U);
  prv_putreg(tim, TIMER_CAR_OFFSET, UINT32_MAX);
  if (prv_getreg(tim, TIMER_CAR_OFFSET) != UINT32_MAX) {
    return -ENOTSUP;
  }
  prv_putreg(tim, TIMER_PSC_OFFSET, 0U);
  prv_putreg(tim, TIMER_SWEVG_OFFSET, TIMER_SWEVG_UPG);
  prv_putreg(tim, TIMER_INTF_OFFSET, 0U);
  prv_putreg(tim, TIMER_DMAINTEN_OFFSET, TIMER_DMAINTEN_CH0IE);
  prv_putreg(tim, TIMER_CTL0_OFFSET, TIMER_CTL0_CEN);
  pbl_irq_enable(tim->irq);
  state->started = true;

  return 0;
}

int pbl_timer_gd32_timer_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_gd32_timer *tim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_gd32_timer_cs, cs.dev)->tim;
  int ret;

  ret = prv_start(tim);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_mhz(tim->cs, tim->state->rate_mhz);

  return 0;
}

int pbl_timer_gd32_timer_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_gd32_timer *tim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_gd32_timer_ce, ce.dev)->tim;
  int ret;

  ret = prv_start(tim);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(tim->ce, (uint32_t)(tim->state->rate_mhz / 1000U));

  return 0;
}

#include PBL_DT_INSTANCES(gd_gd32e507_timer)
