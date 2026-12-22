/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/pwm.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_haptics_pwm PWM vibrator
 * @ingroup drivers_haptics
 * @brief @ref drivers_haptics driver for a vibration motor driven by a PWM output.
 *
 * The duty cycle follows the amplitude, 100% being full amplitude. A bidirectional motor is
 * driven through an H-bridge in locked anti-phase instead: 50% holds it still, and the amplitude
 * takes the duty cycle from 50% up to 100%. It is braked when turned off, driven the other way
 * for CONFIG_HAPTICS_PWM_BRAKE_MS at the amplitude it ran at.
 *
 * @code{.c}
 * PBL_HAPTICS_PWM_DEFINE(s_vibe, "vibrator", PBL_GPIO(&dt_gpiof, 4, 0), nullptr, true,
 *                        PBL_PWM(&s_pwm10.ctrl, 0, PBL_PWM_HZ(22000), 0));
 *
 * const struct pbl_haptics *const HAPTICS = &s_vibe;
 * @endcode
 * @{
 */

/** @brief PWM vibrator driver state, owned by the driver. */
struct pbl_haptics_pwm_state {
  /** Amplitude it vibrates at, 0 when off. */
  uint8_t amplitude;
  /** Holds a reference on the supply. */
  bool powered;
};

/** @brief PWM vibrator. */
struct pbl_haptics_pwm {
  /** Haptic actuator. */
  struct pbl_haptics haptics;
  /** Driver state. */
  struct pbl_haptics_pwm_state *state;
  /** Optional enable output, active while the motor is driven. */
  struct pbl_gpio enable;
  /** Optional supply of the motor, on while it is driven. */
  const struct pbl_regulator *supply;
  /** Driven in both directions, through an H-bridge in locked anti-phase. */
  bool bidirectional;
  /** PWM output, with the period to run it at. */
  struct pbl_pwm pwm;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_haptics_ops pbl_haptics_pwm_ops;
/** @endcond */

/**
 * @brief Define a PWM vibrator.
 *
 * @param sym Symbol of the actuator.
 * @param _name Name.
 * @param _enable Enable output, from PBL_GPIO(), or PBL_GPIO_NONE.
 * @param _supply Supply of the motor, or nullptr.
 * @param _bidirectional Whether the motor is driven in both directions.
 * @param ... PWM output, from PBL_PWM(), with the period to run it at.
 */
#define PBL_HAPTICS_PWM_DEFINE(sym, _name, _enable, _supply, _bidirectional, ...)            \
  PBL_HAPTICS_STATE_DEFINE(sym);                                                             \
  static struct pbl_haptics_pwm_state sym##_pwm_state;                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_haptics_pwm, struct pbl_haptics, haptics) = {          \
    .haptics = PBL_HAPTICS_INIT(                                                             \
        sym, _name, nullptr, &pbl_haptics_pwm_ops, .actuator = PBL_HAPTICS_ACTUATOR_ERM,     \
        .caps = PBL_HAPTICS_CAP_AMPLITUDE | ((_bidirectional) ? PBL_HAPTICS_CAP_BRAKE : 0U), \
        .amplitude_max = PBL_HAPTICS_AMPLITUDE_MAX),                                         \
    .state = &sym##_pwm_state,                                                               \
    .enable = _enable,                                                                       \
    .supply = _supply,                                                                       \
    .bidirectional = (_bidirectional),                                                       \
    .pwm = __VA_ARGS__,                                                                      \
  }

/** @} */
