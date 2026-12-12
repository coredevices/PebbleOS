/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_spi_pl022 Arm PL022 SPI
 * @ingroup drivers_spi
 * @brief @ref drivers_spi driver for the Arm PrimeCell PL022 SSP/SPI controller.
 *
 * Operates as master with 8-bit MSB-first frames and GPIO chip selects. Longer writes go through
 * the transmit DMA channel when there is one.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_pl022_state {
  const struct pbl_spi_xfer *xfer;
  uint32_t tx_pos;
  uint32_t rx_pos;
  uint32_t cr0;
  uint32_t cpsr;
  bool dma_draining;
};
/** @endcond */

/** @brief Arm PL022 SPI bus. */
struct pbl_spi_pl022 {
  /** SPI bus. */
  struct pbl_spi_bus bus;
  /** Driver runtime state. */
  struct pbl_spi_pl022_state *state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Controller clock (sspclk). */
  struct pbl_clk clk;
  /** Default pin control state, or empty. */
  struct pbl_pinctrl pinctrl;
  /** Optional reset line, or empty. */
  struct pbl_reset rst;
  /** Transmit DMA channel, or NULL. */
  const struct pbl_dma_chan *dma_tx;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_bus_ops pbl_spi_pl022_ops;
void pbl_spi_pl022_irq_handler(const struct pbl_spi_pl022 *spi);
/** @endcond */

/**
 * @brief Define an Arm PL022 SPI bus.
 *
 * @param sym Symbol of the bus.
 * @param _name Name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _clk Controller clock, from PBL_CLK().
 * @param _pinctrl Default pin control state, or NULL.
 * @param _rst Reset line, from PBL_RESET(), or empty initializer.
 * @param _dma_tx Transmit DMA channel, or NULL.
 * @param ... Chip select GPIOs, from PBL_GPIO().
 */
#define PBL_SPI_PL022_DEFINE(sym, _name, _base, _irq, _clk, _pinctrl, _rst, _dma_tx, ...) \
  PBL_SPI_BUS_STATE_DEFINE(sym, __VA_ARGS__);                                             \
  static struct pbl_spi_pl022_state sym##_pl022_state;                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_pl022, struct pbl_spi_bus, bus){                \
    .bus = PBL_SPI_BUS_INIT(sym, _name, nullptr, &pbl_spi_pl022_ops),                     \
    .state = &sym##_pl022_state,                                                          \
    .base = (_base),                                                                      \
    .irq = (_irq),                                                                        \
    .clk = _clk,                                                                          \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                         \
    .rst = _rst,                                                                          \
    .dma_tx = (_dma_tx),                                                                  \
  };                                                                                      \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_SPI_PL022_IRQ_PRIO, pbl_spi_pl022_irq_handler, &sym##_inst, 0)

/** @} */
