/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_rp2350 RP2350
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the Raspberry Pi RP2350.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller pbl_clk_rp2350;
/** @endcond */

/** @brief Clock controller. */
#define RP2350_CLOCKS (&pbl_clk_rp2350)

/**
 * @name Clocks
 *
 * Numbered as in dt-bindings/clock/raspberrypi,rp2350-clocks.h.
 * @{
 */
#define RP2350_CLK_REF  0
#define RP2350_CLK_SYS  1
#define RP2350_CLK_PERI 2
#define RP2350_CLK_USB  3
#define RP2350_CLK_ADC  4
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_RP2350_NUM_CLKS 5U

struct pbl_clk_rp2350_state {
  struct pbl_clk_notifier sys_nb;
};
/** @endcond */

/** @brief RP2350 clock controller. */
struct pbl_clk_rp2350 {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Mutable runtime state. */
  struct pbl_clk_rp2350_state *state;
  /** CLOCKS registers. */
  uintptr_t base;
  /** XOSC clock. */
  struct pbl_clk xosc;
  /** ROSC clock. */
  struct pbl_clk rosc;
  /** PLL_SYS clock. */
  struct pbl_clk pll_sys;
  /** PLL_USB clock. */
  struct pbl_clk pll_usb;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_rp2350_ops;
int pbl_clk_rp2350_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the RP2350 clock controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base CLOCKS registers.
 * @param _xosc XOSC clock, from PBL_CLK().
 * @param _rosc ROSC clock, from PBL_CLK().
 * @param _pll_sys PLL_SYS clock, from PBL_CLK().
 * @param _pll_usb PLL_USB clock, from PBL_CLK().
 * @param ... Assigned clocks, from PBL_CLK_ASSIGNED().
 */
#define PBL_CLK_RP2350_DEFINE(sym, _name, _base, _xosc, _rosc, _pll_sys, _pll_usb, ...)         \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_RP2350_NUM_CLKS);                                \
  static struct pbl_clk_rp2350_state sym##_rp2350_state;                                        \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_rp2350, struct pbl_clk_controller, ctrl) = {          \
    .ctrl =                                                                                     \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_rp2350_init, nullptr, &pbl_clk_rp2350_ops), \
    .state = &sym##_rp2350_state,                                                               \
    .base = (_base),                                                                            \
    .xosc = _xosc,                                                                              \
    .rosc = _rosc,                                                                              \
    .pll_sys = _pll_sys,                                                                        \
    .pll_usb = _pll_usb,                                                                        \
    .assigned = sym##_assigned,                                                                 \
  }

/** @} */
