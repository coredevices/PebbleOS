/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_rp2350_xosc RP2350 XOSC
 * @ingroup drivers_clk
 * @brief Crystal oscillator (XOSC) driver for the Raspberry Pi RP2350.
 * @{
 */

/** @brief RP2350 XOSC crystal oscillator. */
struct pbl_clk_rp2350_xosc {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** XOSC registers. */
  uintptr_t base;
  /** External crystal reference clock. */
  struct pbl_clk parent;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_rp2350_xosc_ops;
int pbl_clk_rp2350_xosc_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an RP2350 XOSC oscillator instance, clock 0 of its controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base XOSC registers.
 * @param _parent External crystal reference clock, from PBL_CLK().
 */
#define PBL_CLK_RP2350_XOSC_DEFINE(sym, _name, _base, _parent)                              \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, 1U);                                                 \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_rp2350_xosc, struct pbl_clk_controller, ctrl) = { \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_rp2350_xosc_init, nullptr,          \
                                    &pbl_clk_rp2350_xosc_ops),                              \
    .base = (_base),                                                                        \
    .parent = _parent,                                                                      \
  }

/** @} */
