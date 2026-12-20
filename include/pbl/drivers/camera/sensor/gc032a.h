/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/camera/sensor/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>

/**
 * @defgroup drivers_camera_sensor_gc032a GalaxyCore GC032A
 * @ingroup drivers_camera_sensor
 * @brief @ref drivers_camera_sensor driver for the GalaxyCore GC032A.
 *
 * A VGA sensor with an image processor, on an 8-bit parallel bus and configured over I2C, which
 * the driver has send 320x240 frames. The sensor only answers while its input clock runs, which
 * the driver enables to identify it and while it sends frames.
 *
 * @code{.c}
 * PBL_CAMERA_SENSOR_GC032A_DEFINE(s_sensor, "gc032a", &s_i2c1, 0x21, PBL_CLK(&s_mclk, 0),
 *                                 PBL_GPIO_NONE, PBL_GPIO_NONE);
 * @endcode
 * @{
 */

/** @brief GalaxyCore GC032A. */
struct pbl_camera_sensor_gc032a {
  /** Image sensor. */
  struct pbl_camera_sensor sensor;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Input clock (MCLK). */
  struct pbl_clk mclk;
  /** Reset pin, optional. */
  struct pbl_gpio reset;
  /** Power down pin, optional. */
  struct pbl_gpio powerdown;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_camera_sensor_ops pbl_camera_sensor_gc032a_ops;
extern const struct pbl_camera_mode pbl_camera_sensor_gc032a_modes[2];
/** @endcond */

/**
 * @brief Define a GalaxyCore GC032A.
 *
 * @param sym Symbol of the sensor.
 * @param _name Name.
 * @param _bus I2C bus.
 * @param _addr I2C address.
 * @param _mclk Input clock, from PBL_CLK().
 * @param _reset Reset pin, or PBL_GPIO_NONE.
 * @param _powerdown Power down pin, or PBL_GPIO_NONE.
 */
#define PBL_CAMERA_SENSOR_GC032A_DEFINE(sym, _name, _bus, _addr, _mclk, _reset, _powerdown)       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_camera_sensor_gc032a, struct pbl_camera_sensor, sensor) = { \
    .sensor = PBL_CAMERA_SENSOR_INIT(sym, _name, &(_bus)->dev, &pbl_camera_sensor_gc032a_ops,     \
                                     pbl_camera_sensor_gc032a_modes),                             \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                              \
    .mclk = _mclk,                                                                                \
    .reset = _reset,                                                                              \
    .powerdown = _powerdown,                                                                      \
  }

/** @} */
