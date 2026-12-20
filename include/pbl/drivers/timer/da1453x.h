/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_timer_da1453x DA1453X timers
 * @ingroup drivers_timer
 * @brief @ref drivers_timer devices on the timers of the Renesas DA1453X.
 *
 * Timer0 is a clock event device: its 16-bit on-counter, on the Timer0 clock divided by 10,
 * raises one interrupt each time it runs out, and another as it starts. It stops in deep sleep.
 * Timer1 is a clock source: its 11-bit counter runs free on the low power clock, in the timer
 * power domain.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_da1453x_timer0_state {
  bool starting;
};

struct pbl_timer_da1453x_timer0 {
  struct pbl_clockevent ce;
  struct pbl_timer_da1453x_timer0_state *state;
  uintptr_t base;
  pbl_irq_t irq;
  struct pbl_clk clk;
};

struct pbl_timer_da1453x_timer1 {
  struct pbl_clocksource cs;
  uintptr_t base;
  struct pbl_clk clk;
};

extern const struct pbl_clockevent_ops pbl_timer_da1453x_timer0_ops;
extern const struct pbl_clocksource_ops pbl_timer_da1453x_timer1_ops;
int pbl_timer_da1453x_timer0_init(const struct pbl_device *dev);
int pbl_timer_da1453x_timer1_init(const struct pbl_device *dev);
void pbl_timer_da1453x_timer0_isr(const struct pbl_timer_da1453x_timer0 *timer);

#define PBL_TIMER_DA1453X_TIMER0__MIN_DELTA 2U
#define PBL_TIMER_DA1453X_TIMER0__MAX_DELTA 0xffffU
#define PBL_TIMER_DA1453X_TIMER1__BITS      11U
/** @endcond */

/**
 * @brief Define a clock event device on Timer0.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Timer0 clock, from PBL_CLK().
 */
#define PBL_TIMER_DA1453X_TIMER0_DEFINE(sym, _name, _base, _irq, _clk)                            \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  static struct pbl_timer_da1453x_timer0_state sym##_timer0_state;                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_timer_da1453x_timer0, struct pbl_clockevent, ce) = {        \
    .ce = PBL_CLOCKEVENT_INIT(sym, _name, pbl_timer_da1453x_timer0_init, nullptr,                 \
                              &pbl_timer_da1453x_timer0_ops, PBL_TIMER_DA1453X_TIMER0__MIN_DELTA, \
                              PBL_TIMER_DA1453X_TIMER0__MAX_DELTA),                               \
    .state = &sym##_timer0_state,                                                                 \
    .base = (_base),                                                                              \
    .irq = (_irq),                                                                                \
    .clk = _clk,                                                                                  \
  };                                                                                              \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_TIMER_DA1453X_IRQ_PRIO, pbl_timer_da1453x_timer0_isr,          \
                      &sym##_inst, 0)

/**
 * @brief Define a clock source on Timer1.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Low power clock, from PBL_CLK().
 */
#define PBL_TIMER_DA1453X_TIMER1_DEFINE(sym, _name, _base, _clk)                               \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_timer_da1453x_timer1, struct pbl_clocksource, cs) = {    \
    .cs = PBL_CLOCKSOURCE_INIT(sym, _name, pbl_timer_da1453x_timer1_init, nullptr,             \
                               &pbl_timer_da1453x_timer1_ops, PBL_TIMER_DA1453X_TIMER1__BITS), \
    .base = (_base),                                                                           \
    .clk = _clk,                                                                               \
  }

/** @} */
