/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/als.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_als_driver Ambient light sensor drivers
 * @ingroup drivers_als
 * @brief Interface for ambient light sensor drivers.
 *
 * A driver embeds a struct pbl_als in its instance, sets it up with
 * PBL_ALS_STATE_DEFINE() and PBL_ALS_INIT(), and implements the
 * struct pbl_als_ops the class calls.
 * @{
 */

/** @brief Ambient light sensor driver operations, called with the device lock held. */
struct pbl_als_ops {
  /** Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a negative errno. */
  int (*init)(const struct pbl_als *als);
  /** Read the light level, in raw counts. */
  int (*read)(const struct pbl_als *als, uint32_t *level);
  /**
   * Optional. Apply the sampling state: @p active while primed, @p sampling while primed and not
   * suspended.
   */
  int (*set_state)(const struct pbl_als *als, bool active, bool sampling);
};

/** @brief Ambient light sensor runtime state. */
struct pbl_als_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Prime references. */
  uint16_t prime_count;
  /** Suspend references. */
  uint16_t suspend_count;
};

/** @brief Ambient light sensor. */
struct pbl_als {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_als_ops *ops;
  /** Runtime state. */
  struct pbl_als_state *state;
  /** Lux calibration, or NULL if uncalibrated. */
  const struct pbl_als_scale *scale;
};

/**
 * @brief Define the class state of an ambient light sensor.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_ALS_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_als_state sym##_als_state = {.lock = PBL_MUTEX_INITIALIZER}

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_als_class;
/** @endcond */

/**
 * @brief Initialize a struct pbl_als.
 *
 * @param sym Symbol of the instance, as passed to PBL_ALS_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device.
 * @param _ops Driver operations.
 * @param _scale Lux calibration, or NULL.
 */
#define PBL_ALS_INIT(sym, _name, _parent, _ops, _scale)                                  \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_als_dev_init, _parent, &pbl_als_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_als_state,                                                           \
    .scale = (_scale),                                                                   \
  }

/** @cond INTERNAL_HIDDEN */
int pbl_als_dev_init(const struct pbl_device *dev);
/** @endcond */

/** @} */
