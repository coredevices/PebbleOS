/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_haptics_aw8623x AW8623X
 * @ingroup drivers_haptics
 * @brief Awinic AW8623X @ref drivers_haptics driver, driving an LRA in continuous mode.
 * @{
 */

/** @brief AW8623X driver state, owned by the driver. */
struct pbl_haptics_aw8623x_state {
  /** Drive amplitude, up to @ref PBL_HAPTICS_AMPLITUDE_MAX. */
  uint8_t amplitude;
};

/** @brief AW8623X haptic driver. */
struct pbl_haptics_aw8623x {
  /** Haptic actuator, child of the I2C bus. */
  struct pbl_haptics haptics;
  /** Driver state. */
  struct pbl_haptics_aw8623x_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Reset line, active while the chip is held in reset. */
  struct pbl_gpio reset;
  /** Supply, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
/** Resonant frequency the driver is set up for, in Hz. */
#define PBL_HAPTICS_AW8623X_F0_HZ 235U
extern const struct pbl_haptics_ops pbl_haptics_aw8623x_ops;
/** @endcond */

/**
 * @brief Define an AW8623X.
 *
 * @param sym Symbol of the motor driver.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _reset Reset line, from PBL_GPIO().
 * @param _supply Supply, or NULL.
 */
#define PBL_HAPTICS_AW8623X_DEFINE(sym, _bus, _addr, _reset, _supply)                      \
  PBL_HAPTICS_STATE_DEFINE(sym);                                                           \
  static struct pbl_haptics_aw8623x_state sym##_aw8623x_state = {                          \
    .amplitude = PBL_HAPTICS_AMPLITUDE_MAX,                                                \
  };                                                                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_haptics_aw8623x, struct pbl_haptics, haptics) = {    \
    .haptics = PBL_HAPTICS_INIT(sym, "aw8623x", &(_bus)->dev, &pbl_haptics_aw8623x_ops,    \
                                .actuator = PBL_HAPTICS_ACTUATOR_LRA,                      \
                                .caps = PBL_HAPTICS_CAP_AMPLITUDE | PBL_HAPTICS_CAP_BRAKE, \
                                .f0_hz = PBL_HAPTICS_AW8623X_F0_HZ),                       \
    .state = &sym##_aw8623x_state,                                                         \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                       \
    .reset = _reset,                                                                       \
    .supply = (_supply),                                                                   \
  }

/** @} */
