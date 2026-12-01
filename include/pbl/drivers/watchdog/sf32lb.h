/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/watchdog.h>

/**
 * @defgroup drivers_watchdog_sf32lb SiFli SF32LB watchdog
 * @ingroup drivers_watchdog
 * @brief WDT1 of the SF32LB52 and IWDT of the SF32LB57.
 *
 * The device starts the watchdog when it comes up, with a timeout of
 * @c CONFIG_WATCHDOG_TIMEOUT_MS at the rate of its clock. Until then, the watchdog the
 * bootloader started keeps running.
 * @{
 */

/** @brief Driver state. */
struct pbl_watchdog_sf32lb_state {
  /** Counts per timeout, at the rate of the clock. */
  uint32_t reload;
};

/** @brief Watchdog device. */
struct pbl_watchdog_sf32lb {
  /** Watchdog. */
  struct pbl_watchdog wdt;
  /** Driver state. */
  struct pbl_watchdog_sf32lb_state *state;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
  /** HPSYS configuration registers, routing the watchdog to the reboot, 0 if unused. */
  uintptr_t cfg;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_watchdog_ops pbl_watchdog_sf32lb_ops;
/** @endcond */

/**
 * @brief Define the watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 * @param _cfg HPSYS configuration registers.
 */
#define PBL_WATCHDOG_SF32LB_DEFINE(sym, _name, _base, _clk, _cfg)                  \
  PBL_WATCHDOG_STATE_DEFINE(sym);                                                  \
  static struct pbl_watchdog_sf32lb_state sym##_sf32lb_state;                      \
  PBL_DEVICE_INSTANCE(sym, struct pbl_watchdog_sf32lb, struct pbl_watchdog, wdt) { \
    .wdt = PBL_WATCHDOG_INIT(sym, _name, nullptr, &pbl_watchdog_sf32lb_ops),       \
    .state = &sym##_sf32lb_state, .base = (_base), .clk = _clk, .cfg = (_cfg),     \
  }

/** @} */
