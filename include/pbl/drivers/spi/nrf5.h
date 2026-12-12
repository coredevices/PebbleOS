/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/soc/nordic/psel.h>

/**
 * @defgroup drivers_spi_nrf5 nRF5 SPI
 * @ingroup drivers_spi
 * @brief @ref drivers_spi bus driver for the nRF5 SPIM peripheral.
 *
 * Transfers run through EasyDMA, so their buffers must be in data RAM, and are at most 65535
 * bytes. The clock runs at 125 kHz to 8 MHz, or up to 32 MHz on SPIM3.
 *
 * During a transfer SCK and MOSI are outputs and MISO an input. Between transfers, once the
 * chip select is released, all three are disconnected, so they rest at the level their wiring
 * flags or the board give them, e.g. @c GPIO_PULL_DOWN or an external pull-up; SCK is driven
 * at the device's clock polarity again before the SPIM is enabled. MOSI and MISO may be left
 * unconnected. An instance connects its interrupt itself, with priority
 * @c CONFIG_SPI_NRF5_IRQ_PRIO:
 *
 * @code{.c}
 * PBL_SPI_NRF5_DEFINE(s_spi3, "spi3", 0x4002f000, PBL_SOC_IRQN_SPIM3, true,
 *                     PBL_GPIO(&dt_gpio0, 6, 0), PBL_SOC_NRF_PSEL(0, 6),
 *                     PBL_GPIO(&dt_gpio0, 8, 0), PBL_SOC_NRF_PSEL(0, 8),
 *                     PBL_GPIO_NONE, PBL_SOC_NRF_PSEL_DISCONNECTED, PBL_GPIO(&dt_gpio1, 3, 0));
 * @endcode
 * @{
 */

/** @brief nRF5 SPI bus. */
struct pbl_spi_nrf5 {
  /** SPI bus. */
  struct pbl_spi_bus bus;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Whether it is SPIM3, which runs up to 32 MHz. */
  bool spim3;
  /** SCK pin. */
  struct pbl_gpio sck;
  /** SCK pin select value. */
  uint32_t sck_psel;
  /** MOSI pin, or unconnected. */
  struct pbl_gpio mosi;
  /** MOSI pin select value. */
  uint32_t mosi_psel;
  /** MISO pin, or unconnected. */
  struct pbl_gpio miso;
  /** MISO pin select value. */
  uint32_t miso_psel;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_bus_ops pbl_spi_nrf5_ops;
/** @endcond */

/**
 * @brief Define an nRF5 SPI bus.
 *
 * @param sym Symbol of the bus.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _spim3 Whether it is SPIM3, which runs up to 32 MHz.
 * @param _sck SCK pin, from PBL_GPIO().
 * @param _sck_psel SCK pin select value, from PBL_SOC_NRF_PSEL().
 * @param _mosi MOSI pin, from PBL_GPIO(), or unconnected.
 * @param _mosi_psel MOSI pin select value, from PBL_SOC_NRF_PSEL().
 * @param _miso MISO pin, from PBL_GPIO(), or unconnected.
 * @param _miso_psel MISO pin select value, from PBL_SOC_NRF_PSEL().
 * @param ... Chip select pins, from PBL_GPIO(), by chip select number.
 */
#define PBL_SPI_NRF5_DEFINE(sym, _name, _base, _irq, _spim3, _sck, _sck_psel, _mosi, _mosi_psel, \
                            _miso, _miso_psel, ...)                                              \
  PBL_SPI_BUS_STATE_DEFINE(sym, __VA_ARGS__);                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_nrf5, struct pbl_spi_bus, bus){                        \
    .bus = PBL_SPI_BUS_INIT(sym, _name, nullptr, &pbl_spi_nrf5_ops),                             \
    .base = (_base),                                                                             \
    .irq = (_irq),                                                                               \
    .spim3 = (_spim3),                                                                           \
    .sck = _sck,                                                                                 \
    .sck_psel = (_sck_psel),                                                                     \
    .mosi = _mosi,                                                                               \
    .mosi_psel = (_mosi_psel),                                                                   \
    .miso = _miso,                                                                               \
    .miso_psel = (_miso_psel),                                                                   \
  };                                                                                             \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_SPI_NRF5_IRQ_PRIO, pbl_spi_nrf5_irq_handler, &sym##_inst, 0)

/**
 * @brief SPIM interrupt handler, connected by PBL_SPI_NRF5_DEFINE().
 *
 * @param spi Bus.
 */
void pbl_spi_nrf5_irq_handler(const struct pbl_spi_nrf5 *spi);

/** @} */
