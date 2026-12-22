/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/als/driver.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_als_ltr303 LTR-303ALS
 * @ingroup drivers_als
 * @brief Lite-On LTR-303ALS @ref drivers_als driver.
 *
 * Levels are in lux, without anything over the sensor: computed from its visible and infrared
 * channels, at the highest gain the light allows. While primed the sensor samples continuously;
 * otherwise each read wakes it for a conversion.
 * @{
 */

/** @brief LTR-303ALS driver state, owned by the driver. */
struct pbl_als_ltr303_state {
  /** Primed. */
  bool active;
  /** Continuous sampling enabled. */
  bool sampling;
  /** Gain in use, an index among the supported ones. */
  uint8_t gain;
  /** Last level read. */
  uint32_t cached_level;
  /** @ref cached_level is of the current window. */
  bool cache_valid;
};

/** @brief LTR-303ALS ambient light sensor. */
struct pbl_als_ltr303 {
  /** Ambient light sensor, child of the I2C bus. */
  struct pbl_als als;
  /** Driver state. */
  struct pbl_als_ltr303_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Supply, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_als_ops pbl_als_ltr303_ops;
extern const struct pbl_als_scale pbl_als_ltr303_scale;
/** @endcond */

/**
 * @brief Define an LTR-303ALS.
 *
 * @param sym Symbol of the sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _supply Supply, or NULL.
 */
#define PBL_ALS_LTR303_DEFINE(sym, _bus, _addr, _supply)                                          \
  PBL_ALS_STATE_DEFINE(sym);                                                                      \
  static struct pbl_als_ltr303_state sym##_ltr303_state;                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_als_ltr303, struct pbl_als, als) = {                        \
    .als = PBL_ALS_INIT(sym, "ltr303", &(_bus)->dev, &pbl_als_ltr303_ops, &pbl_als_ltr303_scale), \
    .state = &sym##_ltr303_state,                                                                 \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                              \
    .supply = (_supply),                                                                          \
  }

/** @} */
