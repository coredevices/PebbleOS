/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/gpio/nrf5_gpiote.h>
#include <pbl/drivers/pwm/driver.h>

/**
 * @defgroup drivers_pwm_nrf5_rtc nRF5 RTC PWM
 * @ingroup drivers_pwm
 * @brief @ref drivers_pwm controller driver generating a PWM output with an nRF5 RTC.
 *
 * One channel, generated without the CPU or the high-frequency clock: the RTC counts the 32768 Hz
 * low-frequency clock, and PPI connects its compare events to GPIOTE tasks driving the output,
 * one at the end of the period, which also clears the counter, and one at the end of the duty
 * cycle. The period and duty cycle resolution is one RTC tick, about 30.5 us. A 0% or 100% duty
 * cycle stops the RTC and holds the output.
 *
 * @code{.c}
 * PBL_PWM_NRF5_RTC_DEFINE(s_extcomin, "extcomin", 0x40024000, 0x40006000,
 *                         PBL_CLK(NRF52_CLOCK, NRF52_CLK_LFCLK), PBL_GPIO(&dt_gpio1, 15, 0));
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_pwm_nrf5_rtc_state {
  uint32_t rate_hz;
  uint8_t gpiote_ch;
  uint8_t ppi_ch[2];
};
/** @endcond */

/** @brief nRF5 RTC PWM controller. */
struct pbl_pwm_nrf5_rtc {
  /** PWM controller. */
  struct pbl_pwm_controller ctrl;
  /** Driver runtime state. */
  struct pbl_pwm_nrf5_rtc_state *state;
  /** Output. */
  struct pbl_gpio out;
  /** Output pin select value. */
  uint32_t out_psel;
  /** Registers of an RTC not used by anything else. */
  uintptr_t base;
  /** GPIOTE driving the output. */
  const struct pbl_gpio_nrf5_gpiote *gpiote;
  /** LFCLK, which the RTC counts. */
  struct pbl_clk lfclk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pwm_controller_ops pbl_pwm_nrf5_rtc_ops;
int pbl_pwm_nrf5_rtc_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an nRF5 RTC PWM controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers of an RTC not used by anything else.
 * @param _gpiote GPIOTE driving the output.
 * @param _lfclk LFCLK, from PBL_CLK().
 * @param _out Output, from PBL_GPIO().
 * @param _out_psel Output pin select value, from PBL_SOC_NRF_PSEL().
 */
#define PBL_PWM_NRF5_RTC_DEFINE(sym, _name, _base, _gpiote, _lfclk, _out, _out_psel)     \
  PBL_PWM_CONTROLLER_STATE_DEFINE(sym, 1);                                               \
  static struct pbl_pwm_nrf5_rtc_state sym##_nrf5_rtc_state;                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pwm_nrf5_rtc, struct pbl_pwm_controller, ctrl) = { \
    .ctrl = PBL_PWM_CONTROLLER_INIT(sym, _name, pbl_pwm_nrf5_rtc_init, nullptr,          \
                                    &pbl_pwm_nrf5_rtc_ops),                              \
    .state = &sym##_nrf5_rtc_state,                                                      \
    .out = _out,                                                                         \
    .out_psel = (_out_psel),                                                             \
    .base = (_base),                                                                     \
    .gpiote = (_gpiote),                                                                 \
    .lfclk = _lfclk,                                                                     \
  }

/** @} */
