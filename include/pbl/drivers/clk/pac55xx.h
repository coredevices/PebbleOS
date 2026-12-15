/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_pac55xx PAC55XX SCC
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the Qorvo PAC55XX System and Clock Control.
 *
 * The free-running clock, FRCLK, takes the ring oscillator, the trimmed 4 MHz reference or the
 * external clock input, and feeds the PLL. The system clock, SCLK, runs on FRCLK or on the PLL,
 * and divides into HCLK, which runs the CPU, and ACLK, for the PWM timers. PCLK, the clock of
 * the peripherals, divides HCLK. None of them gates.
 *
 * The ring oscillator always runs: the memory controller clocks the flash from it.
 * @{
 */

/**
 * @name Clock IDs
 * @{
 */
/** Ring oscillator, 20 MHz untrimmed. */
#define PAC55XX_CLK_ROSC 0
/** Trimmed RC oscillator, 4 MHz. */
#define PAC55XX_CLK_CLKREF 1
/** Free-running clock, FRCLK: ROSC, CLKREF or EXTCLK. */
#define PAC55XX_CLK_FRCLK 2
/** PLL, on FRCLK. */
#define PAC55XX_CLK_PLL 3
/** System clock, SCLK: FRCLK or the PLL. */
#define PAC55XX_CLK_SCLK 4
/** AHB clock, HCLK, which also runs the CPU. */
#define PAC55XX_CLK_HCLK 5
/** Auxiliary clock, ACLK, of the PWM timers. */
#define PAC55XX_CLK_ACLK 6
/** APB clock, PCLK, of the peripherals. */
#define PAC55XX_CLK_PCLK 7
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_PAC55XX_NUM_CLKS 8

struct pbl_clk_pac55xx_state {
  bool sclk_on_pll;
};

extern const struct pbl_clk_controller pbl_clk_pac55xx;
extern const struct pbl_clk_controller_ops pbl_clk_pac55xx_ops;
int pbl_clk_pac55xx_init(const struct pbl_device *dev);
/** @endcond */

/** @brief Clock controller. */
#define PAC55XX_SCC (&pbl_clk_pac55xx)

/** @brief PAC55XX SCC. */
struct pbl_clk_pac55xx {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Runtime state. */
  struct pbl_clk_pac55xx_state *state;
  /** Registers. */
  uintptr_t base;
  /** External clock input, or none. */
  struct pbl_clk extclk;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/**
 * @brief Define the SCC.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _extclk External clock input, from PBL_CLK(), or PBL_CLK_NONE.
 * @param ... Assigned clocks, PBL_CLK_ASSIGNED() initializers.
 */
#define PBL_CLK_PAC55XX_DEFINE(sym, _name, _base, _extclk, ...)                                   \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_PAC55XX_NUM_CLKS);                                 \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                           \
  static struct pbl_clk_pac55xx_state sym##_pac55xx_state;                                        \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_pac55xx, struct pbl_clk_controller, ctrl) = {           \
    .ctrl =                                                                                       \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_pac55xx_init, nullptr, &pbl_clk_pac55xx_ops), \
    .state = &sym##_pac55xx_state,                                                                \
    .base = (_base),                                                                              \
    .extclk = _extclk,                                                                            \
    .assigned = sym##_assigned,                                                                   \
  }

/** @} */
