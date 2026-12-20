/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_spi_da1453x DA1453X SPI controller
 * @ingroup drivers_spi
 * @brief @ref drivers_spi driver for the SPI controller of the Renesas DA1453X.
 *
 * Shifts 8-bit words through the 4-byte FIFOs, refilled from the interrupt.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_da1453x_state {
  const struct pbl_spi_xfer *xfer;
  uint32_t tx;
  uint32_t rx;
  uint16_t ctrl;
};
/** @endcond */

/** @brief DA1453X SPI controller. */
struct pbl_spi_da1453x {
  /** SPI bus. */
  struct pbl_spi_bus bus;
  /** Transfer state. */
  struct pbl_spi_da1453x_state *xfer_state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Controller clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_bus_ops pbl_spi_da1453x_ops;
/** @endcond */

/**
 * @brief Define a DA1453X SPI controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Controller clock, from PBL_CLK().
 * @param _pinctrl Default pin control state, or NULL.
 * @param ... Chip select GPIOs, from PBL_GPIO().
 */
#define PBL_SPI_DA1453X_DEFINE(sym, _name, _base, _irq, _clk, _pinctrl, ...)                       \
  PBL_SPI_BUS_STATE_DEFINE(sym, __VA_ARGS__);                                                      \
  static struct pbl_spi_da1453x_state sym##_da1453x_state;                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_da1453x, struct pbl_spi_bus, bus) = {                    \
    .bus = PBL_SPI_BUS_INIT(sym, _name, nullptr, &pbl_spi_da1453x_ops),                            \
    .xfer_state = &sym##_da1453x_state,                                                            \
    .base = (_base),                                                                               \
    .irq = (_irq),                                                                                 \
    .clk = _clk,                                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_SPI_DA1453X_IRQ_PRIO, pbl_spi_da1453x_irq_handler, &sym##_inst, \
                      0)

/**
 * @brief Controller interrupt handler, connected by PBL_SPI_DA1453X_DEFINE().
 *
 * @param spi Controller.
 */
void pbl_spi_da1453x_irq_handler(const struct pbl_spi_da1453x *spi);

/** @} */
