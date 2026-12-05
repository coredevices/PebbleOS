/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/power/charger.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_charger_driver Charger drivers
 * @ingroup drivers_charger
 * @brief Interface for charger drivers.
 *
 * A driver embeds a struct pbl_charger in its instance, sets it up with
 * PBL_CHARGER_STATE_DEFINE() and PBL_CHARGER_INIT(), and implements the
 * struct pbl_charger_ops the class calls.
 * @{
 */

/** @brief Charger driver operations, called with the device lock held. */
struct pbl_charger_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_charger *charger);
  /** Check whether external power is present. */
  int (*is_online)(const struct pbl_charger *charger, bool *online);
  /** Get the charge status. */
  int (*get_status)(const struct pbl_charger *charger, enum pbl_charger_status *status);
  /** Optional. Measure the battery. */
  int (*get_measurements)(const struct pbl_charger *charger, struct pbl_charger_measurements *meas);
  /** Optional. Allow charging or not. */
  int (*enable)(const struct pbl_charger *charger, bool enable);
  /** Optional. Let the battery supply a high current or not. */
  int (*set_high_load)(const struct pbl_charger *charger, bool high_load);
};

/** @brief Charger runtime state. */
struct pbl_charger_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Serializes reports and changes to the listeners. */
  struct pbl_mutex report_lock;
  /** Listeners. */
  struct pbl_charger_listener *listeners;
  /** Number of high load requests held. */
  uint8_t high_load_count;
};

/** @brief Charger. */
struct pbl_charger {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_charger_ops *ops;
  /** Runtime state. */
  struct pbl_charger_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_charger_class;
int pbl_charger_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a charger.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_CHARGER_STATE_DEFINE(sym)                     \
  PBL_DEVICE_STATE_DEFINE(sym);                           \
  static struct pbl_charger_state sym##_charger_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                        \
    .report_lock = PBL_MUTEX_INITIALIZER,                 \
  }

/**
 * @brief Initialize a struct pbl_charger.
 *
 * @param sym Symbol of the instance, as passed to PBL_CHARGER_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_CHARGER_INIT(sym, _name, _parent, _ops)                                              \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_charger_dev_init, _parent, &pbl_charger_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_charger_state,                                                               \
  }

/**
 * @brief Report that external power was connected or removed, for drivers.
 *
 * From thread context.
 *
 * @param charger Charger.
 */
void pbl_charger_report_online_changed(const struct pbl_charger *charger);

/** @} */
