/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_gpio_pac55xx PAC55XX GPIO
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio ports of the Qorvo PAC55XX.
 *
 * Each port carries an @ref drivers_intc controller whose lines are its pins, on edges or levels.
 * A pin interrupts only as an input. The System and Clock Control holds the pulls and the
 * multiplexer of the pins, which a configured pin leaves on GPIO.
 * @{
 */

/** @brief PAC55XX GPIO port. */
struct pbl_gpio_pac55xx {
  /** GPIO port. */
  struct pbl_gpio_port port;
  /** Registers. */
  uintptr_t base;
  /** SCC registers. */
  uintptr_t scc;
  /** Port number, from A. */
  uint8_t index;
  /** Interrupt line. */
  pbl_irq_t irq;
};

/** @cond INTERNAL_HIDDEN */
#define PBL_GPIO_PAC55XX_PORT_STRIDE 0x400U

struct pbl_gpio_pac55xx_intc {
  struct pbl_intc intc;
  const struct pbl_gpio_pac55xx *port;
};

extern const struct pbl_gpio_port_ops pbl_gpio_pac55xx_port_ops;
extern const struct pbl_intc_ops pbl_gpio_pac55xx_intc_ops;
int pbl_gpio_pac55xx_init(const struct pbl_device *dev);
void pbl_gpio_pac55xx_irq_handler(const struct pbl_gpio_pac55xx *gpio);
/** @endcond */

/**
 * @brief Define a PAC55XX GPIO port and its interrupt controller, sym_intc.
 *
 * @param sym Symbol of the port, a struct pbl_gpio_port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line, a plain number.
 * @param _num_pins Number of pins.
 * @param _scc SCC registers.
 * @param _pinctrl Registers of the pin controller, of port A.
 */
#define PBL_GPIO_PAC55XX_DEFINE(sym, _name, _base, _irq, _num_pins, _scc, _pinctrl)        \
  extern const struct pbl_intc sym##_intc;                                                 \
  PBL_DEVICE_STATE_DEFINE(sym);                                                            \
  PBL_INTC_STATE_DEFINE(sym##_intc, _num_pins);                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_pac55xx, struct pbl_gpio_port, port) = {        \
    .port = PBL_GPIO_PORT_INIT(sym, _name, pbl_gpio_pac55xx_init, nullptr,                 \
                               &pbl_gpio_pac55xx_port_ops, _num_pins, &sym##_intc),        \
    .base = (_base),                                                                       \
    .scc = (_scc),                                                                         \
    .index = (uint8_t)(((_base) - (_pinctrl)) / PBL_GPIO_PAC55XX_PORT_STRIDE),             \
    .irq = (_irq),                                                                         \
  };                                                                                       \
  PBL_DEVICE_INSTANCE(sym##_intc, struct pbl_gpio_pac55xx_intc, struct pbl_intc, intc) = { \
    .intc = PBL_INTC_INIT(sym##_intc, _name "_intc", nullptr, &sym##_inst.port.dev,        \
                          &pbl_gpio_pac55xx_intc_ops),                                     \
    .port = &sym##_inst,                                                                   \
  };                                                                                       \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_GPIO_PAC55XX_IRQ_PRIO, pbl_gpio_pac55xx_irq_handler,    \
                      &sym##_inst, 0)

/** @} */
