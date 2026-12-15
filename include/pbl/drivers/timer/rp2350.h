/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/reset.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_timer_rp2350 RP2350 timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on an RP2350 64-bit timer.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_rp2350;

struct pbl_timer_rp2350_state {
  uint64_t rate_mhz;
  bool started;
};

struct pbl_timer_rp2350 {
  struct pbl_timer_rp2350_state *state;
  const struct pbl_clocksource *cs;
  const struct pbl_clockevent *ce;
  uintptr_t base;
  pbl_irq_t irq;
  struct pbl_clk clk;
  struct pbl_reset rst;
};

struct pbl_timer_rp2350_cs {
  struct pbl_clocksource cs;
  const struct pbl_timer_rp2350 *timer;
};

struct pbl_timer_rp2350_ce {
  struct pbl_clockevent ce;
  const struct pbl_timer_rp2350 *timer;
};

extern const struct pbl_clocksource_ops pbl_timer_rp2350_cs_ops;
extern const struct pbl_clockevent_ops pbl_timer_rp2350_ce_ops;
int pbl_timer_rp2350_cs_init(const struct pbl_device *dev);
int pbl_timer_rp2350_ce_init(const struct pbl_device *dev);
void pbl_timer_rp2350_isr(const struct pbl_timer_rp2350 *timer);

#define PBL_TIMER_RP2350__MIN_DELTA    2U
#define PBL_TIMER_RP2350__COUNTER_BITS 32U
#define PBL_TIMER_RP2350__MAX_DELTA    (UINT32_MAX / 2U)
/** @endcond */

/**
 * @brief Define the clock source and clock event device of an RP2350 timer.
 *
 * They are @c sym_cs and @c sym_ce.
 */
#define PBL_TIMER_RP2350_DEFINE(sym, _name, _base, _irq, _clk, _rst)                        \
  extern const struct pbl_timer_rp2350_cs sym##_cs_inst;                                    \
  extern const struct pbl_timer_rp2350_ce sym##_ce_inst;                                    \
  static struct pbl_timer_rp2350_state sym##_state;                                         \
  static const struct pbl_timer_rp2350 sym##_timer = {                                      \
    .state = &sym##_state,                                                                  \
    .cs = &sym##_cs_inst.cs,                                                                \
    .ce = &sym##_ce_inst.ce,                                                                \
    .base = (_base),                                                                        \
    .irq = (_irq),                                                                          \
    .clk = _clk,                                                                            \
    .rst = _rst,                                                                            \
  };                                                                                        \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                        \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_timer_rp2350_cs, struct pbl_clocksource, cs) = { \
    .cs = PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_timer_rp2350_cs_init, nullptr,          \
                               &pbl_timer_rp2350_cs_ops, PBL_TIMER_RP2350__COUNTER_BITS),   \
    .timer = &sym##_timer,                                                                  \
  };                                                                                        \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                        \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_timer_rp2350_ce, struct pbl_clockevent, ce) = {  \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_timer_rp2350_ce_init, nullptr,           \
                              &pbl_timer_rp2350_ce_ops, PBL_TIMER_RP2350__MIN_DELTA,        \
                              PBL_TIMER_RP2350__MAX_DELTA),                                 \
    .timer = &sym##_timer,                                                                  \
  };                                                                                        \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_TIMER_RP2350_IRQ_PRIO, pbl_timer_rp2350_isr, &sym##_timer, 0)

/** @} */
