/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/camera/sensor/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>

/**
 * @defgroup drivers_camera_sensor_ov2640 OmniVision OV2640
 * @ingroup drivers_camera_sensor
 * @brief @ref drivers_camera_sensor driver for the OmniVision OV2640.
 *
 * A 2 megapixel sensor with an image processor, on an 8-bit parallel bus and configured over I2C.
 * The driver scales its SVGA readout down to the listed modes. The sensor only answers while its
 * input clock runs, which the driver enables to identify it and while it sends frames.
 *
 * @code{.c}
 * PBL_CAMERA_SENSOR_OV2640_DEFINE(s_sensor, "ov2640", &s_i2c1, 0x30, PBL_CLK(&s_mclk, 0),
 *                                 PBL_GPIO_NONE, PBL_GPIO_NONE);
 * @endcode
 * @{
 */

/** @brief OmniVision OV2640. */
struct pbl_camera_sensor_ov2640 {
  /** Image sensor. */
  struct pbl_camera_sensor sensor;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Input clock (XVCLK). */
  struct pbl_clk xvclk;
  /** Reset pin (RESETB), optional. */
  struct pbl_gpio resetb;
  /** Power down pin (PWDN), optional. */
  struct pbl_gpio pwdn;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_camera_sensor_ops pbl_camera_sensor_ov2640_ops;
extern const struct pbl_camera_mode pbl_camera_sensor_ov2640_modes[8];
/** @endcond */

/**
 * @brief Define an OmniVision OV2640.
 *
 * @param sym Symbol of the sensor.
 * @param _name Name.
 * @param _bus I2C bus.
 * @param _addr I2C address.
 * @param _xvclk Input clock, from PBL_CLK().
 * @param _resetb Reset pin, or PBL_GPIO_NONE.
 * @param _pwdn Power down pin, or PBL_GPIO_NONE.
 */
#define PBL_CAMERA_SENSOR_OV2640_DEFINE(sym, _name, _bus, _addr, _xvclk, _resetb, _pwdn)          \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_camera_sensor_ov2640, struct pbl_camera_sensor, sensor) = { \
    .sensor = PBL_CAMERA_SENSOR_INIT(sym, _name, &(_bus)->dev, &pbl_camera_sensor_ov2640_ops,     \
                                     pbl_camera_sensor_ov2640_modes),                             \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                              \
    .xvclk = _xvclk,                                                                              \
    .resetb = _resetb,                                                                            \
    .pwdn = _pwdn,                                                                                \
  }

/** @} */
