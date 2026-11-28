/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_rtc_rp2350 RP2350 RTC
 * @ingroup drivers_rtc
 * @brief @ref drivers_rtc driver for the RP2350 always-on POWMAN millisecond timer.
 * @{
 */

/** @brief RP2350 RTC state. */
struct pbl_rtc_rp2350_state {
  /** Alarm callback, or @c nullptr. */
  pbl_rtc_alarm_callback_t alarm_cb;
  /** Data passed to @ref alarm_cb. */
  void *alarm_user_data;
};

/** @brief RP2350 RTC. */
struct pbl_rtc_rp2350 {
  /** RTC. */
  struct pbl_rtc rtc;
  /** POWMAN registers. */
  uintptr_t base;
  /** Reference clock (XOSC), from PBL_CLK(). */
  struct pbl_clk clk;
  /** Timer alarm interrupt. */
  pbl_irq_t irq;
  /** State. */
  struct pbl_rtc_rp2350_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rtc_ops pbl_rtc_rp2350_ops;
int pbl_rtc_rp2350_init(const struct pbl_device *dev);
void pbl_rtc_rp2350_isr(const struct pbl_rtc_rp2350 *rtc);
/** @endcond */

/**
 * @brief Define the RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base POWMAN registers.
 * @param _clk XOSC reference clock, from PBL_CLK().
 * @param _irq Timer alarm interrupt.
 */
#define PBL_RTC_RP2350_DEFINE(sym, _name, _base, _clk, _irq)                            \
  PBL_DEVICE_STATE_DEFINE(sym);                                                         \
  static struct pbl_rtc_rp2350_state sym##_rtc_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rtc_rp2350, struct pbl_rtc, rtc){                 \
    .rtc = PBL_RTC_INIT(sym, _name, pbl_rtc_rp2350_init, nullptr, &pbl_rtc_rp2350_ops), \
    .base = (_base),                                                                    \
    .clk = _clk,                                                                        \
    .irq = (_irq),                                                                      \
    .state = &sym##_rtc_state,                                                          \
  };                                                                                    \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_RTC_RP2350_IRQ_PRIO, pbl_rtc_rp2350_isr, &sym##_inst, 0)

/** @} */
