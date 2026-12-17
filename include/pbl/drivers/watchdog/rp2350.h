/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/syscon.h>
#include <pbl/drivers/watchdog/driver.h>

/**
 * @defgroup drivers_watchdog_rp2350 RP2350 Watchdog
 * @ingroup drivers_watchdog
 * @brief Watchdog timer of the RP2350.
 *
 * The device starts the watchdog when it comes up, with a timeout of @c CONFIG_WATCHDOG_TIMEOUT_MS
 * (up to about 16.7 s at 1 MHz). It pauses while a debugger halts the CPU, and can be stopped and
 * restarted.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_watchdog_rp2350_state {
  uint32_t reload;
};
/** @endcond */

/** @brief Watchdog device. */
struct pbl_watchdog_rp2350 {
  /** Watchdog. */
  struct pbl_watchdog wdt;
  /** Mutable state. */
  struct pbl_watchdog_rp2350_state *state;
  /** WATCHDOG registers. */
  uintptr_t base;
  /** 1 MHz tick clock, from PBL_CLK(). */
  struct pbl_clk clk;
  /** PSM system controller, for WDSEL reset routing. */
  const struct pbl_syscon *psm;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_watchdog_ops pbl_watchdog_rp2350_ops;
/** @endcond */

/**
 * @brief Define the watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base WATCHDOG registers.
 * @param _clk 1 MHz tick clock, from PBL_CLK().
 * @param _psm PSM system controller.
 */
#define PBL_WATCHDOG_RP2350_DEFINE(sym, _name, _base, _clk, _psm)                    \
  PBL_WATCHDOG_STATE_DEFINE(sym);                                                    \
  static struct pbl_watchdog_rp2350_state sym##_wdt_state;                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_watchdog_rp2350, struct pbl_watchdog, wdt) = { \
    .wdt = PBL_WATCHDOG_INIT(sym, _name, nullptr, &pbl_watchdog_rp2350_ops),         \
    .state = &sym##_wdt_state,                                                       \
    .base = (_base),                                                                 \
    .clk = _clk,                                                                     \
    .psm = (_psm),                                                                   \
  }

/** @} */
