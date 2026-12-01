/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/sf32lb_lptim.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_lptim.h>

// A few clk_rtc cycles
#define COUNTRST_TIMEOUT_US 1000U

static inline uint32_t prv_getreg(const struct pbl_timer_sf32lb_lptim *lptim, uint32_t offset) {
  return pbl_readl(lptim->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_sf32lb_lptim *lptim, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, lptim->base + offset);
}

static const struct pbl_timer_sf32lb_lptim *prv_ce_lptim(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_sf32lb_lptim_ce, ce)->lptim;
}

// The counter runs on the low-power clock: read until two reads agree.
static uint32_t prv_counter(const struct pbl_timer_sf32lb_lptim *lptim) {
  uint32_t cnt;
  uint32_t prev;

  cnt = prv_getreg(lptim, SF32LB52_LPTIM_CNT_OFFSET);
  do {
    prev = cnt;
    cnt = prv_getreg(lptim, SF32LB52_LPTIM_CNT_OFFSET);
  } while (cnt != prev);

  return cnt;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  return prv_counter(PBL_CONTAINER_OF(cs, const struct pbl_timer_sf32lb_lptim_cs, cs)->lptim);
}

static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_sf32lb_lptim *lptim = prv_ce_lptim(ce);
  uint32_t cmp = (prv_counter(lptim) + delta) & LPTIM_ARR_MASK;

  prv_putreg(lptim, SF32LB52_LPTIM_CMP_OFFSET, cmp);
  prv_putreg(lptim, SF32LB52_LPTIM_IER_OFFSET, LPTIM_IER_OCIE | LPTIM_IER_OCWE);
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  prv_putreg(prv_ce_lptim(ce), SF32LB52_LPTIM_IER_OFFSET, 0U);
}

const struct pbl_clocksource_ops pbl_timer_sf32lb_lptim_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_sf32lb_lptim_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

// Follows the clk_rtc calibration.
static void prv_rate_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz) {
  struct pbl_timer_sf32lb_lptim_state *state =
      PBL_CONTAINER_OF(nb, struct pbl_timer_sf32lb_lptim_state, nb);
  const struct pbl_timer_sf32lb_lptim *lptim = state->lptim;

  state->rate_mhz = rate_mhz;
  pbl_clocksource_set_mhz(lptim->cs, rate_mhz);
  pbl_clockevent_set_hz(lptim->ce, (uint32_t)(rate_mhz / 1000U));
}

void pbl_timer_sf32lb_lptim_isr(const struct pbl_timer_sf32lb_lptim *lptim) {
  if ((prv_getreg(lptim, SF32LB52_LPTIM_ISR_OFFSET) & LPTIM_ISR_OC) == 0U) {
    return;
  }

  prv_putreg(lptim, SF32LB52_LPTIM_ICR_OFFSET, LPTIM_ICR_OCCLR | LPTIM_ICR_WKUPCLR);

  pbl_clockevent_handler(lptim->ce);
}

// The clock source and the clock event device share the timer.
static int prv_start(const struct pbl_timer_sf32lb_lptim *lptim) {
  struct pbl_timer_sf32lb_lptim_state *state = lptim->state;
  int ret;

  if (state->started) {
    return 0;
  }

  ret = pbl_clk_get_rate(&lptim->clk, &state->rate_mhz);
  if (ret != 0) {
    return ret;
  }
  state->lptim = lptim;
  state->nb.clk = lptim->clk;
  state->nb.fn = prv_rate_changed;
  pbl_clk_notifier_register(&state->nb);

  // Free running over the whole counter, on clk_rtc.
  prv_putreg(lptim, SF32LB52_LPTIM_CR_OFFSET, 0U);
  prv_putreg(lptim, SF32LB52_LPTIM_IER_OFFSET, 0U);
  prv_putreg(lptim, SF32LB52_LPTIM_CFGR_OFFSET, 0U);
  prv_putreg(lptim, SF32LB52_LPTIM_CR_OFFSET, LPTIM_CR_COUNTRST);
  ret = PBL_POLL_BUSY_US((prv_getreg(lptim, SF32LB52_LPTIM_CR_OFFSET) & LPTIM_CR_COUNTRST) == 0U,
                         10U, COUNTRST_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }
  prv_putreg(lptim, SF32LB52_LPTIM_CR_OFFSET, LPTIM_CR_ENABLE);
  prv_putreg(lptim, SF32LB52_LPTIM_ARR_OFFSET, LPTIM_ARR_MASK);
  prv_putreg(lptim, SF32LB52_LPTIM_ICR_OFFSET, LPTIM_ICR_OCCLR | LPTIM_ICR_WKUPCLR);
  prv_putreg(lptim, SF32LB52_LPTIM_CR_OFFSET, LPTIM_CR_ENABLE | LPTIM_CR_CNTSTRT);
  pbl_irq_enable(lptim->irq);
  state->started = true;

  return 0;
}

int pbl_timer_sf32lb_lptim_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_sf32lb_lptim *lptim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_sf32lb_lptim_cs, cs.dev)->lptim;
  int ret;

  ret = prv_start(lptim);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_mhz(lptim->cs, lptim->state->rate_mhz);

  return 0;
}

int pbl_timer_sf32lb_lptim_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_sf32lb_lptim *lptim =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_sf32lb_lptim_ce, ce.dev)->lptim;
  int ret;

  ret = prv_start(lptim);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(lptim->ce, (uint32_t)(lptim->state->rate_mhz / 1000U));

  return 0;
}

#include PBL_DT_INSTANCES(sifli_sf32lb52_lptim_timer)
