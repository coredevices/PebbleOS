/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_timer_stm32_tim STM32 TIM timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on a 32-bit STM32 general-purpose timer, counting its
 * kernel clock undivided. It stops in Stop mode.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_stm32_tim_state {
  uint64_t rate_mhz;
  bool started;
  /** The event programmed: from a count, a number of counts on, or raised by software. */
  uint32_t start;
  uint32_t delta;
  bool forced;
  /** A match of a compare value replaced since may still be pending. */
  atomic_bool armed;
};

struct pbl_timer_stm32_tim {
  struct pbl_timer_stm32_tim_state *state;
  const struct pbl_clocksource *cs;
  const struct pbl_clockevent *ce;
  uintptr_t base;
  pbl_irq_t irq;
  struct pbl_clk clk;
};

struct pbl_timer_stm32_tim_cs {
  struct pbl_clocksource cs;
  const struct pbl_timer_stm32_tim *tim;
};

struct pbl_timer_stm32_tim_ce {
  struct pbl_clockevent ce;
  const struct pbl_timer_stm32_tim *tim;
};

extern const struct pbl_clocksource_ops pbl_timer_stm32_tim_cs_ops;
extern const struct pbl_clockevent_ops pbl_timer_stm32_tim_ce_ops;
int pbl_timer_stm32_tim_cs_init(const struct pbl_device *dev);
int pbl_timer_stm32_tim_ce_init(const struct pbl_device *dev);
void pbl_timer_stm32_tim_isr(const struct pbl_timer_stm32_tim *tim);

#define PBL_TIMER_STM32_TIM__MIN_DELTA    2U
#define PBL_TIMER_STM32_TIM__COUNTER_BITS 32U
#define PBL_TIMER_STM32_TIM__MAX_DELTA    (PBL_BIT(PBL_TIMER_STM32_TIM__COUNTER_BITS - 1U) - 1U)
/** @endcond */

/**
 * @brief Define the clock source and clock event device of a timer.
 *
 * They are @c sym_cs and @c sym_ce.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 * @param _irq Interrupt line.
 * @param _clk Kernel clock, a struct pbl_clk.
 */
#define PBL_TIMER_STM32_TIM_DEFINE(sym, _name, _base, _irq, _clk)                               \
  extern const struct pbl_timer_stm32_tim_cs sym##_cs_inst;                                     \
  extern const struct pbl_timer_stm32_tim_ce sym##_ce_inst;                                     \
  static struct pbl_timer_stm32_tim_state sym##_state;                                          \
  static const struct pbl_timer_stm32_tim sym##_tim = {                                         \
    .state = &sym##_state,                                                                      \
    .cs = &sym##_cs_inst.cs,                                                                    \
    .ce = &sym##_ce_inst.ce,                                                                    \
    .base = (_base),                                                                            \
    .irq = (_irq),                                                                              \
    .clk = _clk,                                                                                \
  };                                                                                            \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                            \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_timer_stm32_tim_cs, struct pbl_clocksource, cs) = {  \
    .cs = PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_timer_stm32_tim_cs_init, nullptr,           \
                               &pbl_timer_stm32_tim_cs_ops, PBL_TIMER_STM32_TIM__COUNTER_BITS), \
    .tim = &sym##_tim,                                                                          \
  };                                                                                            \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                            \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_timer_stm32_tim_ce, struct pbl_clockevent, ce) = {   \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_timer_stm32_tim_ce_init, nullptr,            \
                              &pbl_timer_stm32_tim_ce_ops, PBL_TIMER_STM32_TIM__MIN_DELTA,      \
                              PBL_TIMER_STM32_TIM__MAX_DELTA),                                  \
    .tim = &sym##_tim,                                                                          \
  };                                                                                            \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_TIMER_STM32_TIM_IRQ_PRIO, pbl_timer_stm32_tim_isr, &sym##_tim, 0)

/** @} */
