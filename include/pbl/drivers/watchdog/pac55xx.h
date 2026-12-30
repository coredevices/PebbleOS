/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/watchdog/driver.h>

/**
 * @defgroup drivers_watchdog_pac55xx PAC55XX WWDT
 * @ingroup drivers_watchdog
 * @brief Windowed watchdog of the Qorvo PAC55XX.
 *
 * The device starts the watchdog when it comes up, with a timeout of
 * @c CONFIG_WATCHDOG_TIMEOUT_MS on the ring oscillator, and no window: a feed is accepted at any
 * time. The watchdog keeps counting while a debugger halts the CPU.
 * @{
 */

/** @brief Watchdog device. */
struct pbl_watchdog_pac55xx {
  /** Watchdog. */
  struct pbl_watchdog wdt;
  /** Registers. */
  uintptr_t base;
  /** Ring oscillator. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_watchdog_ops pbl_watchdog_pac55xx_ops;
/** @endcond */

/**
 * @brief Define the watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Ring oscillator, from PBL_CLK().
 */
#define PBL_WATCHDOG_PAC55XX_DEFINE(sym, _name, _base, _clk)                          \
  PBL_WATCHDOG_STATE_DEFINE(sym);                                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_watchdog_pac55xx, struct pbl_watchdog, wdt) = { \
    .wdt = PBL_WATCHDOG_INIT(sym, _name, nullptr, &pbl_watchdog_pac55xx_ops),         \
    .base = (_base),                                                                  \
    .clk = _clk,                                                                      \
  }

/** @} */
