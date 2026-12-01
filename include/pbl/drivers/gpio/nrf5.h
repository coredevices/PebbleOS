/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/gpio/nrf5_gpiote.h>
#include <pbl/drivers/intc.h>
#include <pbl/util/misc.h>

/**
 * @defgroup drivers_gpio_nrf5 nRF5 GPIO
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio ports of the nRF5 SoCs.
 *
 * Each port carries an @ref drivers_intc controller whose lines are the pins, backed by the GPIOTE
 * IN channels of the @ref drivers_gpio_nrf5_gpiote all ports share. Lines are edge triggered only.
 * @{
 */

/** @brief nRF5 GPIO port. */
struct pbl_gpio_nrf5 {
  /** GPIO port. */
  struct pbl_gpio_port port;
  /** Register base address. */
  uintptr_t base;
  /** Port number. */
  uint8_t index;
  /** GPIOTE the pins interrupt through. */
  const struct pbl_gpio_nrf5_gpiote *gpiote;
};

/**
 * @brief Absolute pin number of a pin, as nrfx takes it.
 *
 * @param gpio Pin on an nRF5 port.
 * @return Absolute pin number.
 */
static inline uint32_t pbl_gpio_nrf5_pin(const struct pbl_gpio *gpio) {
  const struct pbl_gpio_nrf5 *port = PBL_CONTAINER_OF(gpio->port, const struct pbl_gpio_nrf5, port);

  return (port->index * 32U) + gpio->pin;
}

/** @brief Pin select value of pin @p _pin of port @p _port, as the peripherals take it. */
#define PBL_GPIO_NRF5_PSEL(_port, _pin) (((uint32_t)(_port) * 32U) + (uint32_t)(_pin))

/** @brief Pin select value of a signal left disconnected. */
#define PBL_GPIO_NRF5_PSEL_DISCONNECTED 0xFFFFFFFFU

/** @cond INTERNAL_HIDDEN */
struct pbl_gpio_nrf5_intc {
  struct pbl_intc intc;
  const struct pbl_gpio_nrf5 *port;
};

extern const struct pbl_gpio_port_ops pbl_gpio_nrf5_port_ops;
extern const struct pbl_intc_ops pbl_gpio_nrf5_intc_ops;
int pbl_gpio_nrf5_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an nRF5 GPIO port and its interrupt controller, sym_intc.
 *
 * @param sym Symbol of the port, a struct pbl_gpio_port.
 * @param _name Name.
 * @param _base Registers.
 * @param _index Port number.
 * @param _gpiote GPIOTE the pins interrupt through.
 * @param _num_pins Number of pins.
 */
#define PBL_GPIO_NRF5_DEFINE(sym, _name, _base, _index, _gpiote, _num_pins)                      \
  extern const struct pbl_intc sym##_intc;                                                       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  PBL_INTC_STATE_DEFINE(sym##_intc, _num_pins);                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_nrf5, struct pbl_gpio_port, port){                    \
    .port = PBL_GPIO_PORT_INIT(sym, _name, pbl_gpio_nrf5_init, nullptr, &pbl_gpio_nrf5_port_ops, \
                               _num_pins, &sym##_intc),                                          \
    .base = (_base),                                                                             \
    .index = (_index),                                                                           \
    .gpiote = (_gpiote),                                                                         \
  };                                                                                             \
  PBL_DEVICE_INSTANCE(sym##_intc, struct pbl_gpio_nrf5_intc, struct pbl_intc, intc) {            \
    .intc = PBL_INTC_INIT(sym##_intc, _name "_intc", nullptr, &sym##_inst.port.dev,              \
                          &pbl_gpio_nrf5_intc_ops),                                              \
    .port = &sym##_inst,                                                                         \
  }

/** @} */
