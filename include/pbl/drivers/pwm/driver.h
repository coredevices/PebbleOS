/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/pwm.h>

/**
 * @defgroup drivers_pwm_driver PWM controller drivers
 * @ingroup drivers_pwm
 * @brief Interface for PWM controller drivers.
 *
 * A driver embeds a struct pbl_pwm_controller in its instance, sets it up with
 * PBL_PWM_CONTROLLER_STATE_DEFINE() and PBL_PWM_CONTROLLER_INIT(), and implements the
 * struct pbl_pwm_controller_ops the class calls.
 * @{
 */

/** @brief PWM controller driver operations. */
struct pbl_pwm_controller_ops {
  /**
   * Apply a validated state to a channel, rounding times down. Returns 0, @c -EINVAL for a
   * state the controller cannot generate, or another negative errno.
   */
  int (*apply)(const struct pbl_pwm_controller *ctrl, uint8_t channel,
               const struct pbl_pwm_state *state);
  /**
   * Optional. Output one period per duty cycle of a validated sequence on a disabled channel,
   * rounding times down, and leave it disabled. @p state gives the period and the polarity.
   * Returns 0, @c -EINVAL for a sequence the controller cannot generate, @c -ENOTSUP, or another
   * negative errno.
   */
  int (*play_sequence)(const struct pbl_pwm_controller *ctrl, uint8_t channel,
                       const struct pbl_pwm_state *state, uint32_t *duty_cycles, size_t num);
};

/** @brief A PWM controller. */
struct pbl_pwm_controller {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_pwm_controller_ops *ops;
  /** Last applied state of each channel. */
  struct pbl_pwm_state *states;
  /** Number of channels. */
  uint8_t num_channels;
};

/** @brief Class of the PWM controllers. */
extern const struct pbl_device_class pbl_pwm_class;

/**
 * @brief Define the class state of PWM controller @p sym, for the driver's define macro.
 *
 * @param sym Symbol of the controller instance.
 * @param _num_channels Number of channels.
 */
#define PBL_PWM_CONTROLLER_STATE_DEFINE(sym, _num_channels) \
  PBL_DEVICE_STATE_DEFINE(sym);                             \
  static struct pbl_pwm_state sym##_pwm_states[_num_channels]

/**
 * @brief Initializer for the struct pbl_pwm_controller of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_PWM_CONTROLLER_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_PWM_CONTROLLER_INIT(sym, _name, _init, _parent, _ops)             \
  {                                                                           \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_pwm_class), \
    .ops = (_ops),                                                            \
    .states = sym##_pwm_states,                                               \
    .num_channels = sizeof(sym##_pwm_states) / sizeof(sym##_pwm_states[0]),   \
  }

/** @} */
