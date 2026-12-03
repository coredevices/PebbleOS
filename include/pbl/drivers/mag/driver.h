/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/mag.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_mag_driver Magnetometer drivers
 * @ingroup drivers_mag
 * @brief Interface for magnetometer drivers.
 *
 * A driver embeds a struct pbl_mag in its instance, sets it up with PBL_MAG_STATE_DEFINE() and
 * PBL_MAG_INIT(), implements the struct pbl_mag_ops the class calls, and reports each sample with
 * pbl_mag_report_sample().
 * @{
 */

/** @brief Magnetometer driver operations, called with the device lock held. */
struct pbl_mag_ops {
  /** Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a negative errno. */
  int (*init)(const struct pbl_mag *mag);
  /** Optional. Set whether the sensor is mounted rotated by 180 degrees. */
  int (*set_rotated)(const struct pbl_mag *mag, bool rotated);
  /** Set the sampling interval, 0 to stop sampling, returning the one used in @p actual_us. */
  int (*set_sampling_interval)(const struct pbl_mag *mag, uint32_t interval_us,
                               uint32_t *actual_us);
  /** Read the most recent sample. Returns -ENODATA when not sampling. */
  int (*peek)(const struct pbl_mag *mag, MagData *sample);
};

/** @brief Magnetometer runtime state. */
struct pbl_mag_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Listener, or NULL. */
  const struct pbl_mag_listener *listener;
  /** Sampling interval in microseconds, 0 when not sampling. */
  uint32_t sampling_interval_us;
};

/** @brief Magnetometer. */
struct pbl_mag {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_mag_ops *ops;
  /** Runtime state. */
  struct pbl_mag_state *state;
};

/**
 * @brief Define the class state of a magnetometer.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_MAG_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_mag_state sym##_mag_state = {.lock = PBL_MUTEX_INITIALIZER}

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_mag_class;
/** @endcond */

/**
 * @brief Initialize a struct pbl_mag.
 *
 * @param sym Symbol of the instance, as passed to PBL_MAG_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device.
 * @param _ops Driver operations.
 */
#define PBL_MAG_INIT(sym, _name, _parent, _ops)                                          \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_mag_dev_init, _parent, &pbl_mag_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_mag_state,                                                           \
  }

/** @cond INTERNAL_HIDDEN */
int pbl_mag_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Report a new sample to the listener.
 *
 * For drivers. Must be called with the device lock held.
 *
 * @param mag Magnetometer.
 * @param sample Sample.
 */
void pbl_mag_report_sample(const struct pbl_mag *mag, const MagData *sample);

/** @} */
