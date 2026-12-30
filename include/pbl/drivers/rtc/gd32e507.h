/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_rtc_gd32e507 GD32E507 RTC
 * @ingroup drivers_rtc
 * @brief @ref drivers_rtc driver for the RTC of the GigaDevice GD32E507.
 *
 * A 32-bit counter of seconds in the backup domain, which a prescaler clocks from the RTC clock
 * of the RCU, and an alarm on that counter. The counter holds the seconds since the epoch.
 *
 * The prescaler is written while the counter is at zero, and kept by the next boots: writing it
 * restarts the second.
 *
 * The alarm compares for equality. An armed alarm the time is set past fires at once.
 * @{
 */

/** @brief GD32E507 RTC state. */
struct pbl_rtc_gd32e507_state {
  /** Alarm callback, or @c nullptr. */
  pbl_rtc_alarm_callback_t alarm_cb;
  /** Data passed to @ref alarm_cb. */
  void *alarm_user_data;
  /** Time of the alarm. */
  uint32_t alarm;
  /** Longest time from the alarm flag to the counter reading @ref alarm, in microseconds. */
  uint32_t alarm_lead_us;
};

/** @brief GD32E507 RTC. */
struct pbl_rtc_gd32e507 {
  /** RTC. */
  struct pbl_rtc rtc;
  /** Registers. */
  uintptr_t base;
  /** RTC clock, from PBL_CLK(). */
  struct pbl_clk clk;
  /** Clock of the backup interface, from PBL_CLK(). */
  struct pbl_clk bkp_clk;
  /** RTC global interrupt. */
  pbl_irq_t irq;
  /** State. */
  struct pbl_rtc_gd32e507_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rtc_ops pbl_rtc_gd32e507_ops;
int pbl_rtc_gd32e507_init(const struct pbl_device *dev);
void pbl_rtc_gd32e507_isr(const struct pbl_rtc_gd32e507 *rtc);
/** @endcond */

/**
 * @brief Define the RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Registers.
 * @param _clk RTC clock, from PBL_CLK().
 * @param _bkp_clk Clock of the backup interface, from PBL_CLK().
 * @param _irq RTC global interrupt.
 */
#define PBL_RTC_GD32E507_DEFINE(sym, _name, _base, _clk, _bkp_clk, _irq)                    \
  PBL_DEVICE_STATE_DEFINE(sym);                                                             \
  static struct pbl_rtc_gd32e507_state sym##_rtc_state;                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rtc_gd32e507, struct pbl_rtc, rtc) = {                \
    .rtc = PBL_RTC_INIT(sym, _name, pbl_rtc_gd32e507_init, nullptr, &pbl_rtc_gd32e507_ops), \
    .base = (_base),                                                                        \
    .clk = _clk,                                                                            \
    .bkp_clk = _bkp_clk,                                                                    \
    .irq = (_irq),                                                                          \
    .state = &sym##_rtc_state,                                                              \
  };                                                                                        \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_RTC_GD32E507_IRQ_PRIO, pbl_rtc_gd32e507_isr, &sym##_inst, 0)

/** @} */
