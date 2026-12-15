/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/watchdog/driver.h>

/**
 * @defgroup drivers_watchdog_qemu QEMU watchdog
 * @ingroup drivers_watchdog
 * @brief CMSDK APB watchdog of the QEMU Pebble machines.
 *
 * The device starts the watchdog when it comes up, with a timeout of
 * @c CONFIG_WATCHDOG_TIMEOUT_MS. The reset cause comes from the system controller.
 * @{
 */

/** @brief Watchdog device. */
struct pbl_watchdog_qemu {
  /** Watchdog. */
  struct pbl_watchdog wdt;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_watchdog_ops pbl_watchdog_qemu_ops;
/** @endcond */

/**
 * @brief Define the watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 */
#define PBL_WATCHDOG_QEMU_DEFINE(sym, _name, _base)                                \
  PBL_WATCHDOG_STATE_DEFINE(sym);                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_watchdog_qemu, struct pbl_watchdog, wdt) = { \
    .wdt = PBL_WATCHDOG_INIT(sym, _name, nullptr, &pbl_watchdog_qemu_ops),         \
    .base = (_base),                                                               \
  }

/** @} */
