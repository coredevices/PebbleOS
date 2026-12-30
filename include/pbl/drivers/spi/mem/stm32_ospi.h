/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/spi/mem/driver.h>

/**
 * @defgroup drivers_spi_mem_stm32_ospi STM32 OCTOSPI
 * @ingroup drivers_spi_mem
 * @brief @ref drivers_spi_mem driver for the STM32 OCTOSPI controller.
 *
 * Operations run in indirect mode, polled, in single data rate on 1, 2, 4 or 8 lines, with the
 * controller clock divided down to the frequency of the memory, sampling half a cycle late and
 * the delay block bypassed. The controller does not map the memory.
 *
 * @code{.c}
 * PBL_SPI_MEM_STM32_OSPI_DEFINE(s_ospi, "ospi", 0x44021000,
 *                               PBL_CLK(STM32L5_RCC, STM32L5_CLK_OSPI1), &s_ospi_default,
 *                               50000000);
 * @endcode
 * @{
 */

/** @brief STM32 OCTOSPI controller. */
struct pbl_spi_mem_stm32_ospi {
  /** SPI memory controller. */
  struct pbl_spi_mem mem;
  /** Registers. */
  uintptr_t base;
  /** Kernel clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
  /** Highest frequency of the memory, in Hz. */
  uint32_t max_freq_hz;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_mem_ops pbl_spi_mem_stm32_ospi_ops;
/** @endcond */

/**
 * @brief Define an STM32 OCTOSPI controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _pinctrl Default pin control state.
 * @param _max_freq_hz Highest frequency of the memory, in Hz.
 */
#define PBL_SPI_MEM_STM32_OSPI_DEFINE(sym, _name, _base, _clk, _pinctrl, _max_freq_hz) \
  PBL_SPI_MEM_STATE_DEFINE(sym);                                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_mem_stm32_ospi, struct pbl_spi_mem, mem) = { \
    .mem = PBL_SPI_MEM_INIT(sym, _name, nullptr, &pbl_spi_mem_stm32_ospi_ops, 0U),     \
    .base = (_base),                                                                   \
    .clk = _clk,                                                                       \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                      \
    .max_freq_hz = (_max_freq_hz),                                                     \
  }

/** @} */
