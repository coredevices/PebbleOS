/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>
#include <pbl/drivers/syscon.h>

/**
 * @defgroup drivers_clk_da1453x DA1453X CRG
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the Renesas DA1453X clock and reset generator.
 *
 * The system clock runs on the 32 MHz crystal or RC oscillator, halved, and divides into HCLK,
 * which runs the CPU, then PCLK. The serial ports, the SPI and I2C controllers and Timer0 take
 * the system clock through their gates. The low power clock runs the blocks of the timer power
 * domain, which enabling it powers up.
 * @{
 */

/**
 * @name Clock IDs
 * @{
 */
/** RC oscillator, 32 MHz. */
#define DA1453X_CLK_RC32M 0
/** Crystal oscillator, 32 MHz. */
#define DA1453X_CLK_XTAL32M 1
/** System clock: RC32M or XTAL32M, halved. */
#define DA1453X_CLK_SYS 2
/** AHB clock, HCLK, which also runs the CPU. */
#define DA1453X_CLK_HCLK 3
/** APB clock, PCLK. */
#define DA1453X_CLK_PCLK 4
/** UART1 gate. */
#define DA1453X_CLK_UART1 5
/** UART2 gate. */
#define DA1453X_CLK_UART2 6
/** SPI gate. */
#define DA1453X_CLK_SPI 7
/** I2C gate. */
#define DA1453X_CLK_I2C 8
/** Timer0 and Timer2 gate and divider. */
#define DA1453X_CLK_TMR 9
/** RC oscillator, 32 kHz. */
#define DA1453X_CLK_RC32K 10
/** Low power clock. */
#define DA1453X_CLK_LP 11
/** RCX oscillator, which runs at a rate only a calibration tells. */
#define DA1453X_CLK_RCX 12
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_DA1453X_NUM_CLKS 13

extern const struct pbl_clk_controller_ops pbl_clk_da1453x_ops;
int pbl_clk_da1453x_init(const struct pbl_device *dev);
/** @endcond */

/** @brief DA1453X CRG. */
struct pbl_clk_da1453x {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Registers. */
  uintptr_t base;
  /** Reference counter, which measures the RC oscillators against the 32 MHz crystal. */
  const struct pbl_syscon *anamisc;
  /** Always-on CRG, with the bias of the RCX oscillator. */
  const struct pbl_syscon *crg_aon;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/**
 * @brief Define the CRG.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _anamisc Reference counter, a system controller.
 * @param _crg_aon Always-on CRG, a system controller.
 * @param ... Assigned clocks, PBL_CLK_ASSIGNED() initializers.
 */
#define PBL_CLK_DA1453X_DEFINE(sym, _name, _base, _anamisc, _crg_aon, ...)                        \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_DA1453X_NUM_CLKS);                                 \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_da1453x, struct pbl_clk_controller, ctrl) = {           \
    .ctrl =                                                                                       \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_da1453x_init, nullptr, &pbl_clk_da1453x_ops), \
    .base = (_base),                                                                              \
    .anamisc = (_anamisc),                                                                        \
    .crg_aon = (_crg_aon),                                                                        \
    .assigned = sym##_assigned,                                                                   \
  }

/** @} */
