/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/spi/mem/driver.h>

/**
 * @defgroup drivers_spi_mem_gd32_sqpi GD32 SQPI
 * @ingroup drivers_spi_mem
 * @brief @ref drivers_spi_mem driver for the GigaDevice GD32 SQPI controller.
 *
 * The controller runs an operation for each access to the window it maps the memory at: the
 * command and waiting cycles of its registers, the address of the access and its 1, 2 or 4 bytes
 * of data. So:
 *
 * - A read with an address of any length goes as many operations, each with the address of its
 *   data: this takes a command that reads the same from any address, as those of a flash.
 * - A read without address carries up to 4 bytes.
 * - A write carries 1, 2 or 4 bytes, and as many as its address is aligned to: the size of
 *   others is to be adjusted first.
 * - An operation with an address and no data sends the last byte of the address as data.
 *
 * Addresses are of up to 3 bytes, and commands go on a single line.
 *
 * Outside its quad modes the controller drives D2 and D3 low, where a flash that has its quad
 * mode disabled has the inputs that protect and hold it. A board whose flash may be so keeps the
 * two lines high by other means, and gives the memory fewer lines.
 * @{
 */

/** @brief GD32 SQPI controller. */
struct pbl_spi_mem_gd32_sqpi {
  /** SPI memory controller. */
  struct pbl_spi_mem mem;
  /** Registers. */
  uintptr_t base;
  /** Window the memory is mapped at. */
  uintptr_t window;
  /** Bus clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
  /** Highest frequency of the memory, in Hz. */
  uint32_t max_freq_hz;
  /** Lines the memory is read on: 1, 2 or 4. */
  uint8_t rx_width;
  /** Lines the memory is written on: 1, 2 or 4. */
  uint8_t tx_width;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_mem_ops pbl_spi_mem_gd32_sqpi_ops;
/** @endcond */

/**
 * @brief Define a GD32 SQPI controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _window Window the memory is mapped at.
 * @param _clk Bus clock, from PBL_CLK().
 * @param _pinctrl Default pin control state.
 * @param _max_freq_hz Highest frequency of the memory, in Hz.
 * @param _rx_width Lines the memory is read on.
 * @param _tx_width Lines the memory is written on.
 */
#define PBL_SPI_MEM_GD32_SQPI_DEFINE(sym, _name, _base, _window, _clk, _pinctrl, _max_freq_hz, \
                                     _rx_width, _tx_width)                                     \
  PBL_SPI_MEM_STATE_DEFINE(sym);                                                               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_mem_gd32_sqpi, struct pbl_spi_mem, mem) = {          \
    .mem = PBL_SPI_MEM_INIT(sym, _name, nullptr, &pbl_spi_mem_gd32_sqpi_ops, 0U),              \
    .base = (_base),                                                                           \
    .window = (_window),                                                                       \
    .clk = _clk,                                                                               \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                              \
    .max_freq_hz = (_max_freq_hz),                                                             \
    .rx_width = (_rx_width),                                                                   \
    .tx_width = (_tx_width),                                                                   \
  }

/** @} */
