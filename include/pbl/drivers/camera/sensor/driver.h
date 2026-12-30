/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/device.h>
#include <pbl/drivers/camera/sensor.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_camera_sensor_driver Image sensor drivers
 * @ingroup drivers_camera_sensor
 * @brief Interface for image sensor drivers.
 *
 * A driver embeds a struct pbl_camera_sensor in its instance, sets it up with
 * PBL_CAMERA_SENSOR_INIT(), and implements the struct pbl_camera_sensor_ops the class calls.
 * @{
 */

/** @brief Image sensor driver operations. */
struct pbl_camera_sensor_ops {
  /** Optional. Check the sensor is there, and leave it stopped. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_camera_sensor *sensor);
  /** Send frames in one of the modes. Returns 0 or a negative errno. */
  int (*start)(const struct pbl_camera_sensor *sensor, const struct pbl_camera_mode *mode);
  /** Stop sending frames. Returns 0 or a negative errno. */
  int (*stop)(const struct pbl_camera_sensor *sensor);
};

/** @brief An image sensor. */
struct pbl_camera_sensor {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_camera_sensor_ops *ops;
  /** Modes. */
  const struct pbl_camera_mode *modes;
  /** Number of modes. */
  size_t num_modes;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_camera_sensor_class;
int pbl_camera_sensor_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Initializer of the struct pbl_camera_sensor of sensor @p sym, with its device state
 * defined by PBL_DEVICE_STATE_DEFINE().
 *
 * @param sym Symbol of the sensor, with its state defined by PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _modes Modes, an array.
 */
#define PBL_CAMERA_SENSOR_INIT(sym, _name, _parent, _ops, _modes)                 \
  {                                                                               \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_camera_sensor_dev_init, _parent, \
                                 &pbl_camera_sensor_class),                       \
    .ops = (_ops),                                                                \
    .modes = (_modes),                                                            \
    .num_modes = PBL_ARRAY_SIZE(_modes),                                          \
  }

/** @} */
