/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_spi_pac55xx PAC55XX USART in SPI mode
 * @ingroup drivers_spi
 * @brief @ref drivers_spi driver for the USARTs of the Qorvo PAC55XX, in SPI mode.
 *
 * Shifts 8-bit frames through the 8-entry FIFOs, refilled from the interrupt.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_pac55xx_state {
  const struct pbl_spi_xfer *xfer;
  uint32_t tx;
  uint32_t rx;
};
/** @endcond */

/** @brief PAC55XX SPI controller. */
struct pbl_spi_pac55xx {
  /** SPI bus. */
  struct pbl_spi_bus bus;
  /** Transfer state. */
  struct pbl_spi_pac55xx_state *xfer_state;
  /** Registers. */
  uintptr_t base;
  /** SCC registers. */
  uintptr_t scc;
  /** Bit of the USART's mode in the SCC CCSCTL register. */
  uint8_t mode_bit;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** USART clock, PCLK. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_bus_ops pbl_spi_pac55xx_ops;
/** @endcond */

/**
 * @brief Define an SPI controller on a PAC55XX USART.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _scc SCC registers.
 * @param _mode_bit Bit of the USART's mode in the SCC CCSCTL register.
 * @param _irq Interrupt line.
 * @param _clk USART clock, from PBL_CLK().
 * @param _pinctrl Default pin control state, or NULL.
 * @param ... Chip select GPIOs, from PBL_GPIO().
 */
#define PBL_SPI_PAC55XX_DEFINE(sym, _name, _base, _scc, _mode_bit, _irq, _clk, _pinctrl, ...)      \
  PBL_SPI_BUS_STATE_DEFINE(sym, __VA_ARGS__);                                                      \
  static struct pbl_spi_pac55xx_state sym##_pac55xx_state;                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_pac55xx, struct pbl_spi_bus, bus){                       \
    .bus = PBL_SPI_BUS_INIT(sym, _name, nullptr, &pbl_spi_pac55xx_ops),                            \
    .xfer_state = &sym##_pac55xx_state,                                                            \
    .base = (_base),                                                                               \
    .scc = (_scc),                                                                                 \
    .mode_bit = (_mode_bit),                                                                       \
    .irq = (_irq),                                                                                 \
    .clk = _clk,                                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_SPI_PAC55XX_IRQ_PRIO, pbl_spi_pac55xx_irq_handler, &sym##_inst, \
                      0)

/**
 * @brief Controller interrupt handler, connected by PBL_SPI_PAC55XX_DEFINE().
 *
 * @param spi Controller.
 */
void pbl_spi_pac55xx_irq_handler(const struct pbl_spi_pac55xx *spi);

/** @} */
