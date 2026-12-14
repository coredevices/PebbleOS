/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/sensor/driver.h>

/**
 * @defgroup drivers_sensor_w1160 W1160
 * @ingroup drivers_sensor
 * @brief Sensortek W1160 ambient light sensor (compatible sensortek,w1160).
 *
 * Converts once per read, or continuously at 5 Hz while it has a sampling frequency: reads then
 * return the latest conversion, once the first one is done. Its raw values are its 16-bit counts,
 * which the board's lux scale, covering the optical path in front of the part, takes to lux.
 *
 * @code{.c}
 * PBL_W1160_DEFINE(s_w1160, &s_i2c, 0x48, 100, 483, nullptr);
 *
 * const struct pbl_sensor *const ALS = &s_w1160;
 * @endcode
 * @{
 */

/** @brief W1160 runtime state. */
struct pbl_w1160_state {
  /** Converting continuously. */
  bool sampling;
  /** Time continuous conversions started, in ticks. */
  uint64_t sampling_started_ticks;
};

/** @brief W1160 ambient light sensor. */
struct pbl_w1160 {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** Runtime state. */
  struct pbl_w1160_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Supply, @c vdd-supply, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_w1160_ops;
/** @endcond */

/**
 * @brief Define a W1160.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _num Lux per count, numerator.
 * @param _den Lux per count, denominator, above 0.
 * @param _supply Supply, or NULL.
 */
#define PBL_W1160_DEFINE(sym, _bus, _addr, _num, _den, _supply)                                  \
  PBL_SENSOR_STATE_DEFINE(sym);                                                                  \
  static struct pbl_w1160_state sym##_w1160_state;                                               \
  static const struct pbl_sensor_chan sym##_w1160_chans[] = {                                    \
    PBL_SENSOR_CHAN(PBL_SENSOR_ILLUMINANCE, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_U16_LE, _num, \
                    _den, 0, 0),                                                                 \
  };                                                                                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_w1160, struct pbl_sensor, sensor) {                        \
    .sensor = PBL_SENSOR_INIT(sym, "w1160", &(_bus)->dev, &pbl_w1160_ops, sym##_w1160_chans, 0U, \
                              PBL_SENSOR_MOUNT_IDENTITY),                                        \
    .state = &sym##_w1160_state, .i2c = PBL_I2C_DEV(_bus, _addr), .supply = (_supply),           \
  }

/** @} */
