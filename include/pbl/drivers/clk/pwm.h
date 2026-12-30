/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>
#include <pbl/drivers/pwm.h>

/**
 * @defgroup drivers_clk_pwm PWM clocks
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of one clock a PWM channel outputs, as the master clock of
 * an image sensor on a timer pin.
 *
 * The clock runs at half duty with the period of the channel while it is enabled.
 *
 * @code{.c}
 * PBL_CLK_PWM_DEFINE(s_mclk, "mclk", PBL_PWM(&s_timer_pwm, 0, 42, 0), 24000000);
 * @endcode
 * @{
 */

/** @brief PWM clock. */
struct pbl_clk_pwm {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Channel, with the period of the clock. */
  struct pbl_pwm pwm;
  /** Rate in Hz, or 0 for the one of the period. */
  uint32_t rate_hz;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_pwm_ops;
int pbl_clk_pwm_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a PWM clock, clock 0 of its controller.
 *
 * @param sym Symbol of the clock controller.
 * @param _name Name.
 * @param _pwm Channel, from PBL_PWM(), with the period of the clock.
 * @param _rate_hz Exact rate in Hz, for a period that is not a whole number of nanoseconds, or 0.
 * The period is the one of the rate, rounded to a nanosecond.
 */
#define PBL_CLK_PWM_DEFINE(sym, _name, _pwm, _rate_hz)                                        \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, 1);                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_pwm, struct pbl_clk_controller, ctrl) = {           \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_pwm_init, nullptr, &pbl_clk_pwm_ops), \
    .pwm = _pwm,                                                                              \
    .rate_hz = (_rate_hz),                                                                    \
  }

/** @} */
