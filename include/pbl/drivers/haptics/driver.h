/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/haptics.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_haptics_driver Vibration motor drivers
 * @ingroup drivers_haptics
 * @brief Interface for vibration motor drivers.
 *
 * A driver embeds a struct pbl_haptics in its instance, sets it up with
 * PBL_HAPTICS_STATE_DEFINE() and PBL_HAPTICS_INIT(), and implements the struct
 * pbl_haptics_ops the class calls.
 * @{
 */

/** @brief Vibration motor driver operations, called with the device lock held. */
struct pbl_haptics_ops {
  /** Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a negative errno. */
  int (*init)(const struct pbl_haptics *vibe);
  /** Drive the motor at @p strength, starting it if stopped. */
  int (*start)(const struct pbl_haptics *vibe, int8_t strength);
  /** Stop the motor. */
  int (*stop)(const struct pbl_haptics *vibe);
  /** Optional. Calibrate, setting @p cali to the value to persist. */
  int (*calibrate)(const struct pbl_haptics *vibe, uint8_t *cali);
  /** Optional. Apply a value set by calibrate. */
  int (*set_calibration)(const struct pbl_haptics *vibe, uint8_t cali);
};

/** @brief Vibration motor runtime state. */
struct pbl_haptics_state {
  /** Device lock. */
  struct pbl_mutex lock;
};

/** @brief Vibration motor. */
struct pbl_haptics {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_haptics_ops *ops;
  /** Runtime state. */
  struct pbl_haptics_state *state;
  /** Strength that brakes the motor, @ref VIBE_STRENGTH_OFF if the driver cannot brake. */
  int8_t braking_strength;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_haptics_class;
int pbl_haptics_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a vibration motor.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_HAPTICS_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);       \
  static struct pbl_haptics_state sym##_vibe_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize a struct pbl_haptics.
 *
 * @param sym Symbol of the instance, as passed to PBL_HAPTICS_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device.
 * @param _ops Driver operations.
 * @param _braking_strength Strength that brakes the motor, or @ref VIBE_STRENGTH_OFF.
 */
#define PBL_HAPTICS_INIT(sym, _name, _parent, _ops, _braking_strength)                           \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_haptics_dev_init, _parent, &pbl_haptics_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_vibe_state,                                                                  \
    .braking_strength = (_braking_strength),                                                     \
  }

/** @} */
