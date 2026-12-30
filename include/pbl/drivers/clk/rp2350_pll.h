/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>
#include <pbl/drivers/reset.h>

/**
 * @defgroup drivers_clk_rp2350_pll RP2350 PLL
 * @ingroup drivers_clk
 * @brief Phase-locked loop (PLL) driver for the Raspberry Pi RP2350.
 * @{
 */

/** @brief RP2350 PLL controller. */
struct pbl_clk_rp2350_pll {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** PLL registers. */
  uintptr_t base;
  /** Reference clock. */
  struct pbl_clk parent;
  /** PLL reset line. */
  struct pbl_reset rst;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_rp2350_pll_ops;
int pbl_clk_rp2350_pll_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an RP2350 PLL instance, clock 0 of its controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base PLL registers.
 * @param _parent Reference clock, from PBL_CLK().
 * @param _rst PLL reset line, from PBL_RESET().
 * @param ... Assigned clocks, from PBL_CLK_ASSIGNED().
 */
#define PBL_CLK_RP2350_PLL_DEFINE(sym, _name, _base, _parent, _rst, ...)                   \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, 1U);                                                \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_rp2350_pll, struct pbl_clk_controller, ctrl) = { \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_rp2350_pll_init, nullptr,          \
                                    &pbl_clk_rp2350_pll_ops),                              \
    .base = (_base),                                                                       \
    .parent = _parent,                                                                     \
    .rst = _rst,                                                                           \
    .assigned = sym##_assigned,                                                            \
  }

/** @} */
