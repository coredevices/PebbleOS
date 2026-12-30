/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_rtc_stm32 STM32 RTC
 * @ingroup drivers_rtc
 * @brief @ref drivers_rtc driver for the calendar RTC of the STM32F4 and STM32H7, in the backup
 * domain: it keeps counting across resets and in Standby.
 * @{
 */

/** @brief STM32 RTC state. */
struct pbl_rtc_stm32_state {
  /** Alarm callback, or @c nullptr. */
  pbl_rtc_alarm_callback_t alarm_cb;
  /** Data passed to @ref alarm_cb. */
  void *alarm_user_data;
#ifdef CONFIG_RTC_STM32_TIMER
  /** Synchronous prescaler: the timer counts at its value plus one. */
  uint32_t prediv_s;
  /** Taken from the calendar count, for the clock source. */
  uint32_t cs_offset;
  /** Clock event device, and the event programmed: from a count, a number of counts on. */
  const struct pbl_clockevent *ce;
  uint32_t ev_start;
  uint32_t ev_delta;
  bool ev_forced;
  atomic_bool ev_armed;
  /** The minute of the last calendar read, without its seconds, and its seconds since the epoch. */
  uint32_t min_tr;
  uint32_t min_dr;
  time_t min_secs;
#endif
};

/** @brief STM32 RTC. */
struct pbl_rtc_stm32 {
  /** RTC. */
  struct pbl_rtc rtc;
  /** Registers. */
  uintptr_t base;
  /** Bus clock, from PBL_CLK(), or @ref PBL_CLK_NONE where it always runs. */
  struct pbl_clk pclk;
  /** Kernel clock, from PBL_CLK(). */
  struct pbl_clk clk;
  /** Alarm interrupt. */
  struct pbl_irq_spec irq;
  /** State. */
  struct pbl_rtc_stm32_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rtc_ops pbl_rtc_stm32_ops;
int pbl_rtc_stm32_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Registers.
 * @param _pclk Bus clock, from PBL_CLK().
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _irq Alarm interrupt, from PBL_IRQ_SPEC().
 */
#define PBL_RTC_STM32_DEFINE(sym, _name, _base, _pclk, _clk, _irq)                    \
  PBL_DEVICE_STATE_DEFINE(sym);                                                       \
  static struct pbl_rtc_stm32_state sym##_rtc_state;                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rtc_stm32, struct pbl_rtc, rtc) = {             \
    .rtc = PBL_RTC_INIT(sym, _name, pbl_rtc_stm32_init, nullptr, &pbl_rtc_stm32_ops), \
    .base = (_base),                                                                  \
    .pclk = _pclk,                                                                    \
    .clk = _clk,                                                                      \
    .irq = _irq,                                                                      \
    .state = &sym##_rtc_state,                                                        \
  }

/**
 * @brief Define the RTC of the STM32F4, whose bus clock always runs.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Registers.
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _irq Alarm interrupt, from PBL_IRQ_SPEC().
 */
#define PBL_RTC_STM32F4_DEFINE(sym, _name, _base, _clk, _irq)                         \
  PBL_DEVICE_STATE_DEFINE(sym);                                                       \
  static struct pbl_rtc_stm32_state sym##_rtc_state;                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rtc_stm32, struct pbl_rtc, rtc) = {             \
    .rtc = PBL_RTC_INIT(sym, _name, pbl_rtc_stm32_init, nullptr, &pbl_rtc_stm32_ops), \
    .base = (_base),                                                                  \
    .pclk = PBL_CLK_NONE,                                                             \
    .clk = _clk,                                                                      \
    .irq = _irq,                                                                      \
    .state = &sym##_rtc_state,                                                        \
  }

#ifdef CONFIG_RTC_STM32_TIMER
/** @cond INTERNAL_HIDDEN */
struct pbl_rtc_stm32_cs {
  struct pbl_clocksource cs;
  const struct pbl_rtc_stm32 *rtc;
};

struct pbl_rtc_stm32_ce {
  struct pbl_clockevent ce;
  const struct pbl_rtc_stm32 *rtc;
};

extern const struct pbl_clocksource_ops pbl_rtc_stm32_cs_ops;
extern const struct pbl_clockevent_ops pbl_rtc_stm32_ce_ops;
int pbl_rtc_stm32_cs_init(const struct pbl_device *dev);
int pbl_rtc_stm32_ce_init(const struct pbl_device *dev);

#define PBL_RTC_STM32__MIN_DELTA 2U
// Under a minute: the alarm matches the seconds and sub-seconds alone
#define PBL_RTC_STM32__MAX_DELTA (30U * 1024U)
/** @endcond */

/**
 * @brief Define the clock source and clock event device of an RTC defined with
 * PBL_RTC_STM32_DEFINE() or PBL_RTC_STM32F4_DEFINE().
 *
 * They are @c sym_cs and @c sym_ce. The calendar counts the clock source, at the rate of the
 * sub-second counter, and alarm A raises the clock events; both keep running in Stop.
 *
 * @param sym Symbol of the RTC.
 * @param _name Name.
 */
#define PBL_RTC_STM32_TIMER_DEFINE(sym, _name)                                              \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                        \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_rtc_stm32_cs, struct pbl_clocksource, cs) = {    \
    .cs = PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_rtc_stm32_cs_init, &sym##_inst.rtc.dev, \
                               &pbl_rtc_stm32_cs_ops, 32U),                                 \
    .rtc = &sym##_inst,                                                                     \
  };                                                                                        \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                        \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_rtc_stm32_ce, struct pbl_clockevent, ce) = {     \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_rtc_stm32_ce_init, &sym##_inst.rtc.dev,  \
                              &pbl_rtc_stm32_ce_ops, PBL_RTC_STM32__MIN_DELTA,              \
                              PBL_RTC_STM32__MAX_DELTA),                                    \
    .rtc = &sym##_inst,                                                                     \
  }
#endif

/** @} */
