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
 * @defgroup drivers_timer_sf32lb_lptim SF32LB LPTIM timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on an SF32LB LPTIM, counting clk_rtc, which keeps
 * running and wakes the CPU up in deep sleep.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_sf32lb_lptim;

struct pbl_timer_sf32lb_lptim_state {
  const struct pbl_timer_sf32lb_lptim *lptim;
  struct pbl_clk_notifier nb;
  uint64_t rate_mhz;
  bool started;
};

struct pbl_timer_sf32lb_lptim {
  struct pbl_timer_sf32lb_lptim_state *state;
  const struct pbl_clocksource *cs;
  const struct pbl_clockevent *ce;
  uintptr_t base;
  pbl_irq_t irq;
  struct pbl_clk clk;
};

struct pbl_timer_sf32lb_lptim_cs {
  struct pbl_clocksource cs;
  const struct pbl_timer_sf32lb_lptim *lptim;
};

struct pbl_timer_sf32lb_lptim_ce {
  struct pbl_clockevent ce;
  const struct pbl_timer_sf32lb_lptim *lptim;
};

extern const struct pbl_clocksource_ops pbl_timer_sf32lb_lptim_cs_ops;
extern const struct pbl_clockevent_ops pbl_timer_sf32lb_lptim_ce_ops;
int pbl_timer_sf32lb_lptim_cs_init(const struct pbl_device *dev);
int pbl_timer_sf32lb_lptim_ce_init(const struct pbl_device *dev);
void pbl_timer_sf32lb_lptim_isr(const struct pbl_timer_sf32lb_lptim *lptim);

// A compare value at the counter may not match; one more count covers an increment between
// reading the counter and writing the compare value.
#define PBL_TIMER_SF32LB_LPTIM__MIN_DELTA    2U
#define PBL_TIMER_SF32LB_LPTIM__COUNTER_BITS 24U
#define PBL_TIMER_SF32LB_LPTIM__MAX_DELTA (PBL_BIT(PBL_TIMER_SF32LB_LPTIM__COUNTER_BITS - 1U) - 1U)
/** @endcond */

/**
 * @brief Define the clock source and clock event device of an LPTIM.
 *
 * They are @c sym_cs and @c sym_ce.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 * @param _irq Interrupt line.
 * @param _clk Counter clock, clk_rtc, a struct pbl_clk.
 */
#define PBL_TIMER_SF32LB_LPTIM_DEFINE(sym, _name, _base, _irq, _clk)                              \
  extern const struct pbl_timer_sf32lb_lptim_cs sym##_cs_inst;                                    \
  extern const struct pbl_timer_sf32lb_lptim_ce sym##_ce_inst;                                    \
  static struct pbl_timer_sf32lb_lptim_state sym##_state;                                         \
  static const struct pbl_timer_sf32lb_lptim sym##_lptim = {                                      \
    .state = &sym##_state,                                                                        \
    .cs = &sym##_cs_inst.cs,                                                                      \
    .ce = &sym##_ce_inst.ce,                                                                      \
    .base = (_base),                                                                              \
    .irq = (_irq),                                                                                \
    .clk = _clk,                                                                                  \
  };                                                                                              \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                              \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_timer_sf32lb_lptim_cs, struct pbl_clocksource, cs) = { \
    .cs = PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_timer_sf32lb_lptim_cs_init, nullptr,          \
                               &pbl_timer_sf32lb_lptim_cs_ops,                                    \
                               PBL_TIMER_SF32LB_LPTIM__COUNTER_BITS),                             \
    .lptim = &sym##_lptim,                                                                        \
  };                                                                                              \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                              \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_timer_sf32lb_lptim_ce, struct pbl_clockevent, ce) = {  \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_timer_sf32lb_lptim_ce_init, nullptr,           \
                              &pbl_timer_sf32lb_lptim_ce_ops, PBL_TIMER_SF32LB_LPTIM__MIN_DELTA,  \
                              PBL_TIMER_SF32LB_LPTIM__MAX_DELTA),                                 \
    .lptim = &sym##_lptim,                                                                        \
  };                                                                                              \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_TIMER_SF32LB_LPTIM_IRQ_PRIO, pbl_timer_sf32lb_lptim_isr,       \
                      &sym##_lptim, 0)

/** @} */
