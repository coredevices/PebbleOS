/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/haptics.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_haptics_driver Haptics drivers
 * @ingroup drivers_haptics
 * @brief Interface for haptics drivers.
 *
 * A driver embeds a struct pbl_haptics in its instance, sets it up with
 * PBL_HAPTICS_STATE_DEFINE() and PBL_HAPTICS_INIT(), and implements the struct
 * pbl_haptics_ops the class calls.
 * @{
 */

/** @brief Haptics driver operations, called with the device lock held. */
struct pbl_haptics_ops {
  /** Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a negative errno. */
  int (*init)(const struct pbl_haptics *haptics);
  /** Vibrate at @p amplitude, 1 to PBL_HAPTICS_AMPLITUDE_MAX, until off. */
  int (*on)(const struct pbl_haptics *haptics, uint8_t amplitude);
  /** Stop vibrating or playing, braking if the hardware can. */
  int (*off)(const struct pbl_haptics *haptics);
  /** Optional. Start @p primitive, one of the properties' primitives, at @p scale. */
  int (*play)(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
              uint8_t scale, uint32_t *duration_ms);
  /** Optional. Set how @p primitive, one of the properties' primitives, is driven. */
  int (*set_primitive)(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
                       const struct pbl_haptics_primitive_cfg *cfg);
  /** Optional. Calibrate, apply the result and store it in @p data. */
  int (*calibrate)(const struct pbl_haptics *haptics, uint8_t *data, size_t *len);
  /** Optional. Apply a calibration stored by calibrate. */
  int (*set_calibration)(const struct pbl_haptics *haptics, const uint8_t *data, size_t len);
};

/** @brief Haptic actuator runtime state. */
struct pbl_haptics_state {
  /** Device lock. */
  struct pbl_mutex lock;
};

/** @brief Haptic actuator. */
struct pbl_haptics {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_haptics_ops *ops;
  /** Runtime state. */
  struct pbl_haptics_state *state;
  /** Properties. */
  struct pbl_haptics_props props;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_haptics_class;
int pbl_haptics_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a haptic actuator.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_HAPTICS_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);       \
  static struct pbl_haptics_state sym##_haptics_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize a struct pbl_haptics.
 *
 * @param sym Symbol of the instance, as passed to PBL_HAPTICS_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device.
 * @param _ops Driver operations.
 * @param ... Designated initializers of the struct pbl_haptics_props.
 */
#define PBL_HAPTICS_INIT(sym, _name, _parent, _ops, ...)                                         \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_haptics_dev_init, _parent, &pbl_haptics_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_haptics_state,                                                               \
    .props = {__VA_ARGS__},                                                                      \
  }

/** @} */
