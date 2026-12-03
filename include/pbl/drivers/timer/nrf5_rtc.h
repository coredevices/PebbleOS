/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_timer_nrf5_rtc nRF5 RTC timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on an nRF5 RTC, counting the 32.768 kHz
 * low-frequency clock.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_nrf5_rtc_state {
  uint32_t rate_hz;
  bool started;
};

struct pbl_timer_nrf5_rtc {
  struct pbl_timer_nrf5_rtc_state *state;
  const struct pbl_clocksource *cs;
  const struct pbl_clockevent *ce;
  uintptr_t base;
  pbl_irq_t irq;
  struct pbl_clk clk;
};

struct pbl_timer_nrf5_rtc_cs {
  struct pbl_clocksource cs;
  const struct pbl_timer_nrf5_rtc *rtc;
};

struct pbl_timer_nrf5_rtc_ce {
  struct pbl_clockevent ce;
  const struct pbl_timer_nrf5_rtc *rtc;
};

extern const struct pbl_clocksource_ops pbl_timer_nrf5_rtc_cs_ops;
extern const struct pbl_clockevent_ops pbl_timer_nrf5_rtc_ce_ops;
int pbl_timer_nrf5_rtc_cs_init(const struct pbl_device *dev);
int pbl_timer_nrf5_rtc_ce_init(const struct pbl_device *dev);
void pbl_timer_nrf5_rtc_isr(const struct pbl_timer_nrf5_rtc *rtc);

// A compare value 0 or 1 count ahead of the counter may not trigger; one more covers an
// increment between reading the counter and writing the compare value.
#define PBL_TIMER_NRF5_RTC__MIN_DELTA    3U
#define PBL_TIMER_NRF5_RTC__COUNTER_BITS 24U
#define PBL_TIMER_NRF5_RTC__MAX_DELTA    (PBL_BIT(PBL_TIMER_NRF5_RTC__COUNTER_BITS - 1U) - 1U)
/** @endcond */

/**
 * @brief Define the clock source and clock event device of an RTC.
 *
 * They are @c sym_cs and @c sym_ce.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 * @param _irq Interrupt line.
 * @param _clk Low-frequency clock, a struct pbl_clk.
 */
#define PBL_TIMER_NRF5_RTC_DEFINE(sym, _name, _base, _irq, _clk)                              \
  extern const struct pbl_timer_nrf5_rtc_cs sym##_cs_inst;                                    \
  extern const struct pbl_timer_nrf5_rtc_ce sym##_ce_inst;                                    \
  static struct pbl_timer_nrf5_rtc_state sym##_state;                                         \
  static const struct pbl_timer_nrf5_rtc sym##_rtc = {                                        \
    .state = &sym##_state,                                                                    \
    .cs = &sym##_cs_inst.cs,                                                                  \
    .ce = &sym##_ce_inst.ce,                                                                  \
    .base = (_base),                                                                          \
    .irq = (_irq),                                                                            \
    .clk = _clk,                                                                              \
  };                                                                                          \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                          \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_timer_nrf5_rtc_cs, struct pbl_clocksource, cs){    \
    .cs = PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_timer_nrf5_rtc_cs_init, nullptr,          \
                               &pbl_timer_nrf5_rtc_cs_ops, PBL_TIMER_NRF5_RTC__COUNTER_BITS), \
    .rtc = &sym##_rtc,                                                                        \
  };                                                                                          \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                          \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_timer_nrf5_rtc_ce, struct pbl_clockevent, ce){     \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_timer_nrf5_rtc_ce_init, nullptr,           \
                              &pbl_timer_nrf5_rtc_ce_ops, PBL_TIMER_NRF5_RTC__MIN_DELTA,      \
                              PBL_TIMER_NRF5_RTC__MAX_DELTA),                                 \
    .rtc = &sym##_rtc,                                                                        \
  };                                                                                          \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_TIMER_NRF5_RTC_IRQ_PRIO, pbl_timer_nrf5_rtc_isr, &sym##_rtc, 0)

/** @} */
