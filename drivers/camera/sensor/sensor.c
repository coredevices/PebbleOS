/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/camera/sensor/driver.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_camera_sensor_class, "camera-sensor");

int pbl_camera_sensor_get_modes(const struct pbl_camera_sensor *sensor,
                                const struct pbl_camera_mode **modes, size_t *num_modes) {
  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  *modes = sensor->modes;
  *num_modes = sensor->num_modes;

  return 0;
}

int pbl_camera_sensor_start(const struct pbl_camera_sensor *sensor,
                            const struct pbl_camera_mode *mode) {
  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  for (size_t i = 0; i < sensor->num_modes; i++) {
    if (sensor->modes[i].width == mode->width && sensor->modes[i].height == mode->height &&
        sensor->modes[i].format == mode->format) {
      return sensor->ops->start(sensor, &sensor->modes[i]);
    }
  }

  return -EINVAL;
}

int pbl_camera_sensor_stop(const struct pbl_camera_sensor *sensor) {
  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  return sensor->ops->stop(sensor);
}

int pbl_camera_sensor_dev_init(const struct pbl_device *dev) {
  const struct pbl_camera_sensor *sensor =
      PBL_CONTAINER_OF(dev, const struct pbl_camera_sensor, dev);

  if (sensor->ops->init != nullptr) {
    return sensor->ops->init(sensor);
  }

  return 0;
}
