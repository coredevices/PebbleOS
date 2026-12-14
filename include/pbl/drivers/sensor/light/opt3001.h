/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/sensor/driver.h>

/**
 * @defgroup drivers_sensor_opt3001 OPT3001
 * @ingroup drivers_sensor
 * @brief TI OPT3001 ambient light sensor (compatible ti,opt3001).
 *
 * Measures illuminance with its automatic full-scale range, once per read, or continuously with
 * @c CONFIG_SENSOR_LIGHT_OPT3001_ALWAYS_ON. Its raw values are the counts of its result register,
 * the mantissa shifted by the exponent, at 0.01 lx each.
 *
 * @code{.c}
 * PBL_OPT3001_DEFINE(s_opt3001, &s_i2c, 0x44, nullptr);
 *
 * const struct pbl_sensor *const ALS = &s_opt3001;
 * @endcode
 * @{
 */

/** @brief OPT3001 ambient light sensor. */
struct pbl_opt3001 {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Supply, @c vdd-supply, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_opt3001_ops;
extern const struct pbl_sensor_chan pbl_opt3001_chans[1];
/** @endcond */

/**
 * @brief Define an OPT3001.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _supply Supply, or NULL.
 */
#define PBL_OPT3001_DEFINE(sym, _bus, _addr, _supply)                                            \
  PBL_SENSOR_STATE_DEFINE(sym);                                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_opt3001, struct pbl_sensor, sensor) {                      \
    .sensor = PBL_SENSOR_INIT(sym, "opt3001", &(_bus)->dev, &pbl_opt3001_ops, pbl_opt3001_chans, \
                              0U, PBL_SENSOR_MOUNT_IDENTITY),                                    \
    .i2c = PBL_I2C_DEV(_bus, _addr), .supply = (_supply),                                        \
  }

/** @} */
