/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/nrf_grtc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/nrf54l_grtc.h>

#define CC_EVENT CONFIG_TIMER_NRF_GRTC_COMPARE_CHANNEL

#define RATE_HZ 1000000U

// SYSCOUNTER keeps the time in sleep after this many 32.768 kHz cycles without activity, and
// restarts this many before a compare
#define SLEEP_TIMEOUT 5U
#define WAKETIME      4U

#define START_DELAY_US 100U

static inline uint32_t prv_getreg(const struct pbl_timer_nrf_grtc *grtc, uint32_t offset) {
  return pbl_readl(grtc->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_nrf_grtc *grtc, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, grtc->base + offset);
}

static const struct pbl_timer_nrf_grtc *prv_ce_grtc(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_nrf_grtc_ce, ce)->grtc;
}

// Reading the low word latches the high one, with whether SYSCOUNTER was ready, e.g. after a
// wake-up, and whether the low word wrapped since
static uint64_t prv_counter(const struct pbl_timer_nrf_grtc *grtc) {
  uint32_t lo;
  uint32_t hi;

  do {
    lo = prv_getreg(grtc, NRF54L_GRTC_SYSCOUNTERL_OFFSET(grtc->domain));
    hi = prv_getreg(grtc, NRF54L_GRTC_SYSCOUNTERH_OFFSET(grtc->domain));
  } while ((hi & (GRTC_SYSCOUNTERH_BUSY | GRTC_SYSCOUNTERH_OVERFLOW)) != 0U);

  return ((uint64_t)(hi & GRTC_CC_CCH_MASK) << 32) | lo;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  return (uint32_t)prv_counter(PBL_CONTAINER_OF(cs, const struct pbl_timer_nrf_grtc_cs, cs)->grtc);
}

// SYSCOUNTER at or past the compare value sets the event, so a value already passed fires at once
static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_nrf_grtc *grtc = prv_ce_grtc(ce);
  uint64_t cc = prv_counter(grtc) + delta;

  prv_putreg(grtc, NRF54L_GRTC_CC_CCL_OFFSET(CC_EVENT), (uint32_t)cc);
  // Writing CCH enables the channel
  prv_putreg(grtc, NRF54L_GRTC_CC_CCH_OFFSET(CC_EVENT), (uint32_t)(cc >> 32) & GRTC_CC_CCH_MASK);
  prv_putreg(grtc, NRF54L_GRTC_INTENSET_OFFSET(grtc->domain), GRTC_INT_COMPARE(CC_EVENT));
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  const struct pbl_timer_nrf_grtc *grtc = prv_ce_grtc(ce);

  prv_putreg(grtc, NRF54L_GRTC_INTENCLR_OFFSET(grtc->domain), GRTC_INT_COMPARE(CC_EVENT));
  prv_putreg(grtc, NRF54L_GRTC_CC_CCEN_OFFSET(CC_EVENT), 0U);
}

const struct pbl_clocksource_ops pbl_timer_nrf_grtc_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_nrf_grtc_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_nrf_grtc_isr(const struct pbl_timer_nrf_grtc *grtc) {
  if (prv_getreg(grtc, NRF54L_GRTC_EVENTS_COMPARE_OFFSET(CC_EVENT)) == 0U) {
    return;
  }

  prv_putreg(grtc, NRF54L_GRTC_EVENTS_COMPARE_OFFSET(CC_EVENT), 0U);
  // Flush the write so the interrupt does not fire again on return.
  (void)prv_getreg(grtc, NRF54L_GRTC_EVENTS_COMPARE_OFFSET(CC_EVENT));
  prv_putreg(grtc, NRF54L_GRTC_CC_CCEN_OFFSET(CC_EVENT), 0U);

  pbl_clockevent_handler(grtc->ce);
}

// The clock source and the clock event device share the counter. A core that does not control
// the clock controller leaves the low-frequency clock, and the counter it starts, to the one
// that does.
static int prv_start(const struct pbl_timer_nrf_grtc *grtc) {
  if (grtc->state->started) {
    return 0;
  }

#ifdef CONFIG_CLK
  if (pbl_clk_is_connected(&grtc->clk)) {
    int ret = pbl_clk_enable(&grtc->clk);

    if (ret != 0) {
      return ret;
    }
  }
#endif

  prv_putreg(grtc, NRF54L_GRTC_INTENCLR_OFFSET(grtc->domain), UINT32_MAX);
  prv_putreg(grtc, NRF54L_GRTC_CC_CCEN_OFFSET(CC_EVENT), 0U);
  prv_putreg(grtc, NRF54L_GRTC_EVENTS_COMPARE_OFFSET(CC_EVENT), 0U);

  // The GRTC runs on through resets other than at power-on, so a counter left running keeps on
  if ((prv_getreg(grtc, NRF54L_GRTC_MODE_OFFSET) & GRTC_MODE_SYSCOUNTEREN) == 0U) {
    pbl_modifyl(GRTC_CLKCFG_CLKSEL_MASK,
                PBL_FIELD_PREP(GRTC_CLKCFG_CLKSEL_MASK, GRTC_CLKCFG_CLKSEL_LFCLK),
                grtc->base + NRF54L_GRTC_CLKCFG_OFFSET);
    prv_putreg(grtc, NRF54L_GRTC_TIMEOUT_OFFSET, SLEEP_TIMEOUT);
    prv_putreg(grtc, NRF54L_GRTC_WAKETIME_OFFSET, WAKETIME);
    prv_putreg(grtc, NRF54L_GRTC_MODE_OFFSET, GRTC_MODE_AUTOEN);
    prv_putreg(grtc, NRF54L_GRTC_TASKS_START_OFFSET, 1U);
    // SYSCOUNTER starts from the low-frequency counter, running after 3 of its cycles
    pbl_busy_wait_us(START_DELAY_US);
    prv_putreg(grtc, NRF54L_GRTC_MODE_OFFSET, GRTC_MODE_AUTOEN | GRTC_MODE_SYSCOUNTEREN);
  }

  // Keep SYSCOUNTER active while it starts, until it can be read
  prv_putreg(grtc, NRF54L_GRTC_SYSCOUNTER_ACTIVE_OFFSET(grtc->domain), GRTC_SYSCOUNTER_ACTIVE);
  (void)prv_counter(grtc);
  prv_putreg(grtc, NRF54L_GRTC_SYSCOUNTER_ACTIVE_OFFSET(grtc->domain), 0U);

  pbl_irq_enable(grtc->irq);
  grtc->state->started = true;

  return 0;
}

int pbl_timer_nrf_grtc_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_nrf_grtc *grtc =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_nrf_grtc_cs, cs.dev)->grtc;
  int ret;

  ret = prv_start(grtc);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_hz(grtc->cs, RATE_HZ);

  return 0;
}

int pbl_timer_nrf_grtc_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_nrf_grtc *grtc =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_nrf_grtc_ce, ce.dev)->grtc;
  int ret;

  ret = prv_start(grtc);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(grtc->ce, RATE_HZ);

  return 0;
}

#include PBL_DT_INSTANCES(nordic_nrf54l15_grtc)
