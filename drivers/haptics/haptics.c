/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/haptics/driver.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_haptics, CONFIG_DRIVER_HAPTICS_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_haptics_class, "haptics");

static void prv_lock(const struct pbl_haptics *haptics) {
  pbl_mutex_lock(&haptics->state->lock, PBL_FOREVER);
}

static void prv_unlock(const struct pbl_haptics *haptics) {
  pbl_mutex_unlock(&haptics->state->lock);
}

//! Sets the primitives the build is configured with, on a driver that takes them.
static void prv_set_primitives(const struct pbl_haptics *haptics) {
  static const struct pbl_haptics_primitive_cfg s_cfgs[PBL_HAPTICS_PRIMITIVE_COUNT] = {
    [PBL_HAPTICS_PRIMITIVE_TICK] = {CONFIG_HAPTICS_TICK_US, CONFIG_HAPTICS_TICK_AMPLITUDE},
    [PBL_HAPTICS_PRIMITIVE_CLICK] = {CONFIG_HAPTICS_CLICK_US, CONFIG_HAPTICS_CLICK_AMPLITUDE},
    [PBL_HAPTICS_PRIMITIVE_THUD] = {CONFIG_HAPTICS_THUD_US, CONFIG_HAPTICS_THUD_AMPLITUDE},
  };

  if (haptics->ops->set_primitive == nullptr) {
    return;
  }

  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_cfgs); i++) {
    int ret;

    if ((haptics->props.primitives & PBL_BIT(i)) == 0U) {
      continue;
    }

    if (s_cfgs[i].amplitude == 0U || s_cfgs[i].amplitude > haptics->props.amplitude_max) {
      PBL_LOG_WRN("Primitive %u configured out of range", (unsigned int)i);
      continue;
    }

    ret = haptics->ops->set_primitive(haptics, (enum pbl_haptics_primitive)i, &s_cfgs[i]);
    if (ret != 0) {
      PBL_LOG_WRN("Could not set primitive %u (%d)", (unsigned int)i, ret);
    }
  }
}

int pbl_haptics_dev_init(const struct pbl_device *dev) {
  const struct pbl_haptics *haptics = PBL_CONTAINER_OF(dev, const struct pbl_haptics, dev);
  int ret;

  prv_lock(haptics);
  ret = haptics->ops->init(haptics);
  if (ret == 0) {
    prv_set_primitives(haptics);
  }
  prv_unlock(haptics);

  return ret;
}

const struct pbl_haptics_props *pbl_haptics_get_props(const struct pbl_haptics *haptics) {
  return &haptics->props;
}

int pbl_haptics_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  int ret;

  if (amplitude > PBL_HAPTICS_AMPLITUDE_MAX) {
    return -EINVAL;
  }

  if (!pbl_device_is_ready(&haptics->dev)) {
    return -ENODEV;
  }

  if ((haptics->props.caps & PBL_HAPTICS_CAP_AMPLITUDE) == 0U && amplitude != 0U) {
    amplitude = PBL_HAPTICS_AMPLITUDE_MAX;
  }

  prv_lock(haptics);
  if (amplitude == 0U) {
    ret = haptics->ops->off(haptics);
  } else {
    ret = haptics->ops->on(haptics, amplitude);
  }
  prv_unlock(haptics);

  return ret;
}

int pbl_haptics_off(const struct pbl_haptics *haptics) {
  int ret;

  if (!pbl_device_is_ready(&haptics->dev)) {
    return -ENODEV;
  }

  prv_lock(haptics);
  ret = haptics->ops->off(haptics);
  prv_unlock(haptics);

  return ret;
}

int pbl_haptics_play(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
                     uint8_t scale, uint32_t *duration_ms) {
  uint32_t duration = 0U;
  int ret;

  if (scale == 0U || scale > PBL_HAPTICS_AMPLITUDE_MAX) {
    return -EINVAL;
  }

  if (primitive >= PBL_HAPTICS_PRIMITIVE_COUNT ||
      (haptics->props.primitives & PBL_BIT(primitive)) == 0U) {
    return -ENOTSUP;
  }

  if (!pbl_device_is_ready(&haptics->dev)) {
    return -ENODEV;
  }

  prv_lock(haptics);
  ret = haptics->ops->play(haptics, primitive, scale, &duration);
  prv_unlock(haptics);

  if (ret == 0 && duration_ms != nullptr) {
    *duration_ms = duration;
  }

  return ret;
}

int pbl_haptics_set_primitive(const struct pbl_haptics *haptics,
                              enum pbl_haptics_primitive primitive,
                              const struct pbl_haptics_primitive_cfg *cfg) {
  int ret;

  if (primitive >= PBL_HAPTICS_PRIMITIVE_COUNT ||
      (haptics->props.primitives & PBL_BIT(primitive)) == 0U ||
      haptics->ops->set_primitive == nullptr) {
    return -ENOTSUP;
  }

  if (cfg->amplitude == 0U || cfg->amplitude > haptics->props.amplitude_max) {
    return -ERANGE;
  }

  if (!pbl_device_is_ready(&haptics->dev)) {
    return -ENODEV;
  }

  prv_lock(haptics);
  ret = haptics->ops->set_primitive(haptics, primitive, cfg);
  prv_unlock(haptics);

  return ret;
}

int pbl_haptics_calibrate(const struct pbl_haptics *haptics, uint8_t *data, size_t *len) {
  int ret;

  if ((haptics->props.caps & PBL_HAPTICS_CAP_CALIBRATE) == 0U) {
    return -ENOTSUP;
  }

  if (!pbl_device_is_ready(&haptics->dev)) {
    return -ENODEV;
  }

  prv_lock(haptics);
  ret = haptics->ops->calibrate(haptics, data, len);
  prv_unlock(haptics);

  return ret;
}

int pbl_haptics_set_calibration(const struct pbl_haptics *haptics, const uint8_t *data,
                                size_t len) {
  int ret;

  if ((haptics->props.caps & PBL_HAPTICS_CAP_CALIBRATE) == 0U) {
    return -ENOTSUP;
  }

  if (!pbl_device_is_ready(&haptics->dev)) {
    return -ENODEV;
  }

  prv_lock(haptics);
  ret = haptics->ops->set_calibration(haptics, data, len);
  prv_unlock(haptics);

  return ret;
}
