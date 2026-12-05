/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_rp2350_rosc RP2350 ROSC
 * @ingroup drivers_clk
 * @brief Ring oscillator (ROSC) driver for the Raspberry Pi RP2350.
 * @{
 */

/** @brief RP2350 ROSC ring oscillator. */
struct pbl_clk_rp2350_rosc {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** ROSC registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_rp2350_rosc_ops;
/** @endcond */

/**
 * @brief Define an RP2350 ROSC oscillator instance, clock 0 of its controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base ROSC registers.
 */
#define PBL_CLK_RP2350_ROSC_DEFINE(sym, _name, _base)                                        \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, 1U);                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_rp2350_rosc, struct pbl_clk_controller, ctrl) {    \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, nullptr, nullptr, &pbl_clk_rp2350_rosc_ops), \
    .base = (_base),                                                                         \
  }

/** @} */
