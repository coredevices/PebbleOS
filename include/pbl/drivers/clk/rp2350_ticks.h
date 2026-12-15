/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_rp2350_ticks RP2350 TICKS
 * @ingroup drivers_clk
 * @brief Microsecond tick generators (TICKS) for the Raspberry Pi RP2350.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller pbl_clk_rp2350_ticks;
/** @endcond */

/** @brief Tick generators controller. */
#define RP2350_TICKS (&pbl_clk_rp2350_ticks)

/**
 * @name Tick generators
 *
 * Numbered as in dt-bindings/clock/raspberrypi,rp2350-ticks.h.
 * @{
 */
#define RP2350_TICK_PROC0    0
#define RP2350_TICK_PROC1    1
#define RP2350_TICK_TIMER0   2
#define RP2350_TICK_TIMER1   3
#define RP2350_TICK_WATCHDOG 4
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_RP2350_TICKS_NUM_CLKS 5U

struct pbl_clk_rp2350_ticks_state {
  const struct pbl_clk_rp2350_ticks *ticks;
  struct pbl_clk_notifier ref_nb;
};
/** @endcond */

/** @brief RP2350 TICKS controller. */
struct pbl_clk_rp2350_ticks {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Mutable runtime state. */
  struct pbl_clk_rp2350_ticks_state *state;
  /** TICKS registers. */
  uintptr_t base;
  /** clk_ref driving the tick dividers. */
  struct pbl_clk ref;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_rp2350_ticks_ops;
int pbl_clk_rp2350_ticks_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the RP2350 TICKS controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base TICKS registers.
 * @param _ref Reference clock (clk_ref), from PBL_CLK().
 */
#define PBL_CLK_RP2350_TICKS_DEFINE(sym, _name, _base, _ref)                                 \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_RP2350_TICKS_NUM_CLKS);                       \
  static struct pbl_clk_rp2350_ticks_state sym##_ticks_state;                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_rp2350_ticks, struct pbl_clk_controller, ctrl) = { \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_rp2350_ticks_init, nullptr,          \
                                    &pbl_clk_rp2350_ticks_ops),                              \
    .state = &sym##_ticks_state,                                                             \
    .base = (_base),                                                                         \
    .ref = _ref,                                                                             \
  }

/** @} */
