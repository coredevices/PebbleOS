/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_haptics_aw86225 AW86225
 * @ingroup drivers_haptics
 * @brief Awinic AW86225 @ref drivers_haptics driver.
 *
 * Plays a sine cycle at the LRA's resonant frequency from the chip's RAM, with the gain
 * compensated for the supply voltage, in an infinite loop. The chip brakes the LRA when the
 * playback stops.
 * @{
 */

/** @brief What an AW86225 last started. */
enum pbl_haptics_aw86225_playback {
  /** Nothing, the chip is in standby. */
  PBL_HAPTICS_AW86225_IDLE,
  /** Vibrating until turned off. */
  PBL_HAPTICS_AW86225_ON,
};

/** @brief AW86225 driver state, owned by the driver. */
struct pbl_haptics_aw86225_state {
  /** Playback last started. */
  enum pbl_haptics_aw86225_playback playback;
  /** Resonant frequency trim. */
  uint8_t trim_lra;
  /** trim_lra holds a calibration. */
  bool trim_valid;
  /** Supply voltage measured before the last playback, in mV, or 0 if not measured. */
  uint16_t vbat_mv;
};

/** @brief AW86225 haptic driver. */
struct pbl_haptics_aw86225 {
  /** Haptic actuator, child of the I2C bus. */
  struct pbl_haptics haptics;
  /** Driver state. */
  struct pbl_haptics_aw86225_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Reset line, active while the chip is held in reset. */
  struct pbl_gpio reset;
  /** Accepted deviation of the measured resonant frequency, in Hz. */
  uint16_t f0_tolerance_hz;
  /** Rated drive voltage of the LRA, in mV RMS. */
  uint16_t rated_mv;
  /** Measured output as a percentage of the nominal model of the chip. */
  uint8_t gain_percent;
  /** Supply, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
/** Output of a full-scale sample, in mV, given the output gain in percent. */
#define PBL_HAPTICS_AW86225_FULL_SCALE_MV(gain_percent) (4200U * (gain_percent) / 100U)
/** @endcond */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_haptics_ops pbl_haptics_aw86225_ops;
/** @endcond */

/**
 * @brief Define an AW86225.
 *
 * @param sym Symbol of the driver.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _reset Reset line, from PBL_GPIO().
 * @param _f0_hz Nominal resonant frequency of the LRA, in Hz.
 * @param _f0_tolerance_hz Accepted deviation of the measured resonant frequency, in Hz.
 * @param _rated_uv Rated drive voltage of the LRA, in uV RMS.
 * @param _gain_percent Measured output as a percentage of the nominal model of the chip, 50 to
 *        100; 100 applies no correction.
 * @param _supply Supply, or NULL.
 */
#define PBL_HAPTICS_AW86225_DEFINE(sym, _bus, _addr, _reset, _f0_hz, _f0_tolerance_hz, _rated_uv, \
                                   _gain_percent, _supply)                                        \
  static_assert((_gain_percent) >= 50 && (_gain_percent) <= 100, "output gain of 50 to 100%");    \
  static_assert(                                                                                  \
      (_rated_uv) / 1000U * 1414U / 1000U <= PBL_HAPTICS_AW86225_FULL_SCALE_MV(_gain_percent),    \
      "rated voltage exceeds the full-scale output");                                             \
  PBL_HAPTICS_STATE_DEFINE(sym);                                                                  \
  static struct pbl_haptics_aw86225_state sym##_aw86225_state;                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_haptics_aw86225, struct pbl_haptics, haptics) {             \
    .haptics = PBL_HAPTICS_INIT(                                                                  \
        sym, "aw86225", &(_bus)->dev, &pbl_haptics_aw86225_ops,                                   \
        .actuator = PBL_HAPTICS_ACTUATOR_LRA,                                                     \
        .caps = PBL_HAPTICS_CAP_AMPLITUDE | PBL_HAPTICS_CAP_BRAKE | PBL_HAPTICS_CAP_CALIBRATE,    \
        .f0_hz = (_f0_hz)),                                                                       \
    .state = &sym##_aw86225_state, .i2c = PBL_I2C_DEV(_bus, _addr), .reset = _reset,              \
    .f0_tolerance_hz = (_f0_tolerance_hz), .rated_mv = (_rated_uv) / 1000U,                       \
    .gain_percent = (_gain_percent), .supply = (_supply),                                         \
  }

/** @} */
