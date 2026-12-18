/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_spi_stm32f4 STM32F4 SPI
 * @ingroup drivers_spi
 * @brief @ref drivers_spi bus on an STM32F4 SPI controller, or one of the GD32E507 with the same
 * registers.
 *
 * The controller clocks 8-bit frames at its bus clock divided by a power of two, from 2 to 256.
 * Transfers move a byte per interrupt, but those that only write go through the transmit DMA
 * channel when there is one and they are long enough.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_stm32f4_state {
  const struct pbl_spi_xfer *xfer;
  uint32_t pos;
  uint32_t cr1;
};
/** @endcond */

/** @brief STM32F4 SPI bus. */
struct pbl_spi_stm32f4 {
  /** SPI bus. */
  struct pbl_spi_bus bus;
  /** Driver runtime state. */
  struct pbl_spi_stm32f4_state *state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Clock. */
  struct pbl_clk clk;
  /** Default pin control state. */
  struct pbl_pinctrl pinctrl;
  /** Transmit DMA channel, or NULL. */
  const struct pbl_dma_chan *dma_tx;
  /** Receive DMA channel, or NULL: transfers that read use it along with @ref dma_tx. */
  const struct pbl_dma_chan *dma_rx;
  /** Whether the controller has FIFOs and a data size, as the one of the STM32F7. */
  bool fifo;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_bus_ops pbl_spi_stm32f4_ops;
void pbl_spi_stm32f4_irq_handler(const struct pbl_spi_stm32f4 *spi);
/** @endcond */

/**
 * @brief Define an STM32F4 SPI bus.
 *
 * @param sym Symbol of the bus.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Clock, from PBL_CLK().
 * @param _pinctrl Default pin control state.
 * @param _dma_tx Transmit DMA channel, or NULL.
 * @param _dma_rx Receive DMA channel, or NULL.
 * @param ... Chip select GPIOs, from PBL_GPIO().
 */
#define PBL_SPI_STM32F4_DEFINE(sym, _name, _base, _irq, _clk, _pinctrl, _dma_tx, _dma_rx, ...)     \
  PBL_SPI_BUS_STATE_DEFINE(sym, __VA_ARGS__);                                                      \
  static struct pbl_spi_stm32f4_state sym##_stm32f4_state;                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_stm32f4, struct pbl_spi_bus, bus) = {                    \
    .bus = PBL_SPI_BUS_INIT(sym, _name, nullptr, &pbl_spi_stm32f4_ops),                            \
    .state = &sym##_stm32f4_state,                                                                 \
    .base = (_base),                                                                               \
    .irq = (_irq),                                                                                 \
    .clk = _clk,                                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
    .dma_tx = (_dma_tx),                                                                           \
    .dma_rx = (_dma_rx),                                                                           \
    .fifo = false,                                                                                 \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_SPI_STM32F4_IRQ_PRIO, pbl_spi_stm32f4_irq_handler, &sym##_inst, \
                      0)

/**
 * @brief Define an SPI bus with FIFOs, as the ones of the STM32F7, STM32L4 and STM32L5.
 *
 * @param sym Symbol of the bus.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Clock, from PBL_CLK().
 * @param _pinctrl Default pin control state.
 * @param _dma_tx Transmit DMA channel, or NULL.
 * @param _dma_rx Receive DMA channel, or NULL.
 * @param ... Chip select GPIOs, from PBL_GPIO().
 */
#define PBL_SPI_STM32F7_DEFINE(sym, _name, _base, _irq, _clk, _pinctrl, _dma_tx, _dma_rx, ...)     \
  PBL_SPI_BUS_STATE_DEFINE(sym, __VA_ARGS__);                                                      \
  static struct pbl_spi_stm32f4_state sym##_stm32f4_state;                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_stm32f4, struct pbl_spi_bus, bus) = {                    \
    .bus = PBL_SPI_BUS_INIT(sym, _name, nullptr, &pbl_spi_stm32f4_ops),                            \
    .state = &sym##_stm32f4_state,                                                                 \
    .base = (_base),                                                                               \
    .irq = (_irq),                                                                                 \
    .clk = _clk,                                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
    .dma_tx = (_dma_tx),                                                                           \
    .dma_rx = (_dma_rx),                                                                           \
    .fifo = true,                                                                                  \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_SPI_STM32F4_IRQ_PRIO, pbl_spi_stm32f4_irq_handler, &sym##_inst, \
                      0)

/** @} */
