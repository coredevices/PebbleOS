/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/drivers/pinctrl/rp2350.h>
#include <pbl/kernel/irq.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

/**
 * @defgroup drivers_gpio_rp2350 RP2350 GPIO
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio controller for Bank 0 pins on the RP2350.
 *
 * Drives and reads Bank 0 GPIOs through SIO, configures pads through PADS_BANK0, and dispatches
 * per-pin level and edge interrupts through IO_BANK0.
 * @{
 */

/** @brief Maximum Bank 0 pins (30 on RP2350A, 48 on RP2350B). */
#define PBL_GPIO_RP2350_MAX_PINS 48U

/** @cond INTERNAL_HIDDEN */
struct pbl_gpio_rp2350_state {
  uint32_t open_drain[PBL_DIV_ROUND_UP(PBL_GPIO_RP2350_MAX_PINS, 32U)];
  uint8_t irq_events[PBL_GPIO_RP2350_MAX_PINS];
};
/** @endcond */

/** @brief RP2350 GPIO controller. */
struct pbl_gpio_rp2350 {
  /** GPIO port. */
  struct pbl_gpio_port port;
  /** Driver runtime state. */
  struct pbl_gpio_rp2350_state *state;
  /** SIO register base address. */
  uintptr_t sio;
  /** IO_BANK0 register base address. */
  uintptr_t io;
  /** Summary interrupt line (IO_IRQ_BANK0). */
  pbl_irq_t irq;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_gpio_rp2350_intc {
  struct pbl_intc intc;
  const struct pbl_gpio_rp2350 *port;
};

extern const struct pbl_gpio_port_ops pbl_gpio_rp2350_port_ops;
extern const struct pbl_intc_ops pbl_gpio_rp2350_intc_ops;
int pbl_gpio_rp2350_init(const struct pbl_device *dev);
void pbl_gpio_rp2350_irq_handler(const struct pbl_gpio_rp2350 *gpio);
/** @endcond */

/**
 * @brief Define an RP2350 GPIO port and its interrupt controller sym_intc.
 *
 * @param sym Symbol of the port, a struct pbl_gpio_port.
 * @param _name Name.
 * @param _sio SIO registers.
 * @param _io IO_BANK0 registers.
 * @param _irq Summary interrupt line.
 * @param _num_pins Number of pins.
 */
#define PBL_GPIO_RP2350_DEFINE(sym, _name, _sio, _io, _irq, _num_pins)                             \
  extern const struct pbl_intc sym##_intc;                                                         \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  static struct pbl_gpio_rp2350_state sym##_rp2350_state;                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_rp2350, struct pbl_gpio_port, port){                    \
    .port = PBL_GPIO_PORT_INIT(sym, _name, pbl_gpio_rp2350_init, &RP2350_PINCTRL->dev,             \
                               &pbl_gpio_rp2350_port_ops, _num_pins, &sym##_intc),                 \
    .state = &sym##_rp2350_state,                                                                  \
    .sio = (_sio),                                                                                 \
    .io = (_io),                                                                                   \
    .irq = (_irq),                                                                                 \
  };                                                                                               \
  PBL_INTC_STATE_DEFINE(sym##_intc, _num_pins);                                                    \
  PBL_DEVICE_INSTANCE(sym##_intc, struct pbl_gpio_rp2350_intc, struct pbl_intc, intc){             \
    .intc = PBL_INTC_INIT(sym##_intc, _name "_intc", nullptr, &sym##_inst.port.dev,                \
                          &pbl_gpio_rp2350_intc_ops),                                              \
    .port = &sym##_inst,                                                                           \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_GPIO_RP2350_IRQ_PRIO, pbl_gpio_rp2350_irq_handler, &sym##_inst, \
                      0)

/** @} */
