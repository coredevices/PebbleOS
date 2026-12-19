/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/drivers/esc/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/spi.h>

/**
 * @defgroup drivers_esc_lan9252 LAN9252
 * @ingroup drivers_esc
 * @brief @ref drivers_esc driver for the Microchip LAN9252, on SPI.
 *
 * Registers below 0x1000 go through the controller's indirect register interface, the process
 * data RAM through its FIFOs. The interrupt is an edge on the IRQ output, which stays asserted
 * while an AL event of the mask is pending: the stack clears them all before it waits for the
 * next one. The controller reads its SII from a real EEPROM.
 *
 * @code{.c}
 * PBL_ESC_LAN9252_DEFINE(s_lan9252, "lan9252", &s_spi1, 0, 20000000, PBL_SPI_MODE_0,
 *                        PBL_GPIO(&s_gpio1, 6, PBL_GPIO_ACTIVE_LOW | PBL_GPIO_OPEN_DRAIN),
 *                        .irq = PBL_IRQ_SPEC(&s_gpio1_intc, 5, PBL_IRQ_TYPE_EDGE_FALLING));
 * const struct pbl_esc *const ESC = &s_lan9252;
 * @endcode
 * @{
 */

/** @brief Size of the ESC memory: registers, and 4 KiB of process data RAM. */
#define LAN9252_MEM_SIZE 0x2000U

/** @brief LAN9252. */
struct pbl_esc_lan9252 {
  /** Controller, child of the SPI bus. */
  struct pbl_esc esc;
  /** SPI device. */
  struct pbl_spi_dev spi;
  /** RST#, or not connected. */
  struct pbl_gpio reset;
  /** IRQ, an edge interrupt, or not connected. */
  struct pbl_irq_spec irq;
  /** IRQ is an open-drain output. */
  bool open_drain;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_esc_ops pbl_esc_lan9252_ops;
/** @endcond */

/**
 * @brief Define a LAN9252 on SPI.
 *
 * @param sym Symbol of the controller, a struct pbl_esc.
 * @param _name Name.
 * @param _bus SPI bus.
 * @param _cs Chip select index.
 * @param _max_hz Maximum clock frequency, in Hz, up to 80 MHz.
 * @param _mode SPI mode flags, mode 0 or 3.
 * @param _reset RST#, from PBL_GPIO(), or PBL_GPIO_NONE without one.
 * @param ... Designated initializers of the optional @c irq and @c open_drain.
 */
#define PBL_ESC_LAN9252_DEFINE(sym, _name, _bus, _cs, _max_hz, _mode, _reset, ...)         \
  PBL_ESC_STATE_DEFINE(sym);                                                               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_esc_lan9252, struct pbl_esc, esc) = {                \
    .esc = PBL_ESC_INIT(sym, _name, &(_bus)->dev, &pbl_esc_lan9252_ops, LAN9252_MEM_SIZE), \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, _mode),                                         \
    .reset = _reset,                                                                       \
    __VA_ARGS__                                                                            \
  }

/** @} */
