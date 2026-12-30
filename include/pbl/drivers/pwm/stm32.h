/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/pwm/driver.h>

/**
 * @defgroup drivers_pwm_stm32 STM32 TIM PWM
 * @ingroup drivers_pwm
 * @brief @ref drivers_pwm controller driver for the STM32 general-purpose and advanced timers.
 *
 * Up to four channels counting the timer clock, sharing the period: a channel cannot change it
 * while another one runs. Duty cycle changes take effect at the end of the running period, a
 * period change restarts it. A disabled channel drives its inactive level. The timer clock stops
 * in Stop mode, so the system stays out of it while a channel runs.
 *
 * @code{.c}
 * PBL_PINCTRL_STATE_DEFINE(s_tim12_default, STM32_PINCTRL,
 *                          PBL_PINCTRL_STM32_PINMUX(STM32_PINMUX('B', 14, AF9)));
 * PBL_PWM_STM32_DEFINE(s_tim12, "pwm", 0x40001800,
 *                      PBL_CLK(&dt_rcc, STM32F4_APB1_CLOCK(TIM12)), &s_tim12_default);
 * @endcode
 * @{
 */

/** @brief Runtime state of an STM32 TIM PWM controller. */
struct pbl_pwm_stm32_state {
  /** Largest value of the counter, 16 or 32 bits. */
  uint32_t arr_max;
  /** Prescaler and reload of the running period. */
  uint32_t psc;
  uint32_t arr;
  /** Channels running. */
  uint8_t running;
};

/** @brief STM32 TIM PWM controller. */
struct pbl_pwm_stm32 {
  /** PWM controller. */
  struct pbl_pwm_controller ctrl;
  /** Output pins. */
  struct pbl_pinctrl pinctrl;
  /** Timer registers. */
  uintptr_t base;
  /** Timer clock. */
  struct pbl_clk clk;
  /** Runtime state. */
  struct pbl_pwm_stm32_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pwm_controller_ops pbl_pwm_stm32_ops;
int pbl_pwm_stm32_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an STM32 TIM PWM controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Timer registers.
 * @param _clk Timer clock, from PBL_CLK().
 * @param _pinctrl Pin state with the outputs, from PBL_PINCTRL_STATE_DEFINE().
 */
#define PBL_PWM_STM32_DEFINE(sym, _name, _base, _clk, _pinctrl)                                   \
  PBL_PWM_CONTROLLER_STATE_DEFINE(sym, 4);                                                        \
  static struct pbl_pwm_stm32_state sym##_tim_state;                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pwm_stm32, struct pbl_pwm_controller, ctrl) = {             \
    .ctrl = PBL_PWM_CONTROLLER_INIT(sym, _name, pbl_pwm_stm32_init, nullptr, &pbl_pwm_stm32_ops), \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                 \
    .base = (_base),                                                                              \
    .clk = _clk,                                                                                  \
    .state = &sym##_tim_state,                                                                    \
  }

/** @} */
