/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/nrf5_rtc.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/nrf52_rtc.h>

#define CC_EVENT 0U

static inline uint32_t prv_getreg(const struct pbl_timer_nrf5_rtc *rtc, uint32_t offset) {
  return pbl_readl(rtc->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_nrf5_rtc *rtc, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, rtc->base + offset);
}

static const struct pbl_timer_nrf5_rtc *prv_ce_rtc(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_nrf5_rtc_ce, ce)->rtc;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  const struct pbl_timer_nrf5_rtc *rtc =
      PBL_CONTAINER_OF(cs, const struct pbl_timer_nrf5_rtc_cs, cs)->rtc;

  return prv_getreg(rtc, NRF52_RTC_COUNTER_OFFSET);
}

static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_nrf5_rtc *rtc = prv_ce_rtc(ce);
  uint32_t cc = (prv_getreg(rtc, NRF52_RTC_COUNTER_OFFSET) + delta) & RTC_COUNTER_MASK;

  prv_putreg(rtc, NRF52_RTC_CC_OFFSET(CC_EVENT), cc);
  prv_putreg(rtc, NRF52_RTC_INTENSET_OFFSET, RTC_INT_COMPARE(CC_EVENT));
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  prv_putreg(prv_ce_rtc(ce), NRF52_RTC_INTENCLR_OFFSET, RTC_INT_COMPARE(CC_EVENT));
}

const struct pbl_clocksource_ops pbl_timer_nrf5_rtc_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_nrf5_rtc_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_nrf5_rtc_isr(const struct pbl_timer_nrf5_rtc *rtc) {
  if (prv_getreg(rtc, NRF52_RTC_EVENTS_COMPARE_OFFSET(CC_EVENT)) == 0U) {
    return;
  }

  prv_putreg(rtc, NRF52_RTC_EVENTS_COMPARE_OFFSET(CC_EVENT), 0U);
  // Flush the write so the interrupt does not fire again on return.
  (void)prv_getreg(rtc, NRF52_RTC_EVENTS_COMPARE_OFFSET(CC_EVENT));

  pbl_clockevent_handler(rtc->ce);
}

// The clock source and the clock event device share the RTC.
static int prv_start(const struct pbl_timer_nrf5_rtc *rtc) {
  uint64_t rate_mhz;
  int ret;

  if (rtc->state->started) {
    return 0;
  }

  ret = pbl_clk_get_rate(&rtc->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_enable(&rtc->clk);
  if (ret != 0) {
    return ret;
  }
  rtc->state->rate_hz = (uint32_t)(rate_mhz / 1000U);

  prv_putreg(rtc, NRF52_RTC_TASKS_STOP_OFFSET, 1U);
  prv_putreg(rtc, NRF52_RTC_INTENCLR_OFFSET, UINT32_MAX);
  prv_putreg(rtc, NRF52_RTC_EVTEN_OFFSET, 0U);
  prv_putreg(rtc, NRF52_RTC_PRESCALER_OFFSET, 0U);
  prv_putreg(rtc, NRF52_RTC_EVENTS_COMPARE_OFFSET(CC_EVENT), 0U);
  prv_putreg(rtc, NRF52_RTC_TASKS_START_OFFSET, 1U);
  pbl_irq_enable(rtc->irq);
  rtc->state->started = true;

  return 0;
}

int pbl_timer_nrf5_rtc_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_nrf5_rtc *rtc =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_nrf5_rtc_cs, cs.dev)->rtc;
  int ret;

  ret = prv_start(rtc);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_hz(rtc->cs, rtc->state->rate_hz);

  return 0;
}

int pbl_timer_nrf5_rtc_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_nrf5_rtc *rtc =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_nrf5_rtc_ce, ce.dev)->rtc;
  int ret;

  ret = prv_start(rtc);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(rtc->ce, rtc->state->rate_hz);

  return 0;
}

#include PBL_DT_INSTANCES(nordic_nrf52832_rtc_timer)
