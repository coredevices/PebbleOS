/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/regulator.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_regulator_driver Regulator drivers
 * @ingroup drivers_regulator
 * @brief Interface for regulator drivers.
 *
 * A driver embeds a struct pbl_regulator in its instance, sets it up with
 * PBL_REGULATOR_STATE_DEFINE() and PBL_REGULATOR_INIT(), and implements the
 * struct pbl_regulator_ops the class calls.
 * @{
 */

/** @brief Regulator driver operations, called with the device lock held. */
struct pbl_regulator_ops {
  /** Optional. Apply the rail's static configuration. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_regulator *reg);
  /** Switch the rail on. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_regulator *reg);
  /** Switch the rail off. Returns 0 or a negative errno. */
  int (*disable)(const struct pbl_regulator *reg);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_regulator_state {
  struct pbl_mutex lock;
  uint16_t use_count;
};
/** @endcond */

/** @brief A power rail. */
struct pbl_regulator {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_regulator_ops *ops;
  /** Runtime state. */
  struct pbl_regulator_state *state;
  /** Time from switching on until the rail is up, in microseconds. */
  uint32_t enable_time_us;
  /** Switched on at init and never off. */
  bool always_on;
  /** Rail that supplies this one, on as long as this one is, or NULL. */
  const struct pbl_regulator *supply;
};

/**
 * @brief Define the class state of regulator @p sym, for the @c PBL_*_REGULATOR_DEFINE() macro
 * of a driver.
 *
 * @param sym Symbol of the regulator instance.
 */
#define PBL_REGULATOR_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);         \
  static struct pbl_regulator_state sym##_regulator_state = {.lock = PBL_MUTEX_INITIALIZER}

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_regulator_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_regulator of regulator @p sym.
 *
 * @param sym Symbol of the regulator instance, with its state defined by
 * PBL_REGULATOR_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _enable_time_us Time from switching on until the rail is up, in microseconds.
 * @param _always_on Switched on at init and never off.
 * @param ... Rail that supplies this one, if any.
 */
#define PBL_REGULATOR_INIT(sym, _name, _parent, _ops, _enable_time_us, _always_on, ...)          \
  {.dev =                                                                                        \
       PBL_DEVICE_INIT_CLASS(sym, _name, pbl_regulator_dev_init, _parent, &pbl_regulator_class), \
   .ops = (_ops),                                                                                \
   .state = &sym##_regulator_state,                                                              \
   .enable_time_us = (_enable_time_us),                                                          \
   .always_on = (_always_on),                                                                    \
   __VA_OPT__(.supply = (__VA_ARGS__), )}

/**
 * @brief Device init of every regulator: applies the driver's init, then switches the rail on if
 * always-on, off otherwise.
 *
 * @param dev Regulator device.
 * @return 0 or a negative errno.
 */
int pbl_regulator_dev_init(const struct pbl_device *dev);

/** @} */
