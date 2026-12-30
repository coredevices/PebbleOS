/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/device.h>
#include <pbl/drivers/watchdog.h>

/**
 * @defgroup drivers_watchdog_driver Watchdog drivers
 * @ingroup drivers_watchdog
 * @brief Interface for watchdog drivers.
 *
 * A driver embeds a struct pbl_watchdog in its instance, sets it up with
 * PBL_WATCHDOG_STATE_DEFINE() and PBL_WATCHDOG_INIT(), and implements the
 * struct pbl_watchdog_ops the class calls.
 * @{
 */

/** @brief Watchdog driver operations. */
struct pbl_watchdog_ops {
  /** Optional. Configure and start the watchdog. */
  int (*init)(const struct pbl_watchdog *wdt);
  /** Restart the countdown. */
  int (*feed)(const struct pbl_watchdog *wdt);
  /** Optional. Whether the hardware runs, as when the bootloader left it running. */
  bool (*is_running)(const struct pbl_watchdog *wdt);
  /** Optional, with stop. Start the watchdog again after a stop. */
  int (*start)(const struct pbl_watchdog *wdt);
  /** Optional. Stop the watchdog. */
  int (*stop)(const struct pbl_watchdog *wdt);
  /** Optional. Subscribe to the watchdog expiring. */
  int (*set_callback)(const struct pbl_watchdog *wdt, pbl_watchdog_callback_t cb, void *arg);
};

/** @brief Watchdog device. */
struct pbl_watchdog {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_watchdog_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_watchdog_class;
int pbl_watchdog_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the state of a watchdog device.
 *
 * @param sym Symbol of the device.
 */
#define PBL_WATCHDOG_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/**
 * @brief Initializer of a watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _parent Parent device, or nullptr.
 * @param _ops Driver operations.
 */
#define PBL_WATCHDOG_INIT(sym, _name, _parent, _ops)                                               \
  {                                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_watchdog_dev_init, _parent, &pbl_watchdog_class), \
    .ops = (_ops),                                                                                 \
  }

/** @} */
