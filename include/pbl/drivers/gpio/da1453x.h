/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/syscon.h>

/**
 * @defgroup drivers_gpio_da1453x DA1453X GPIO
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio port P0 of the Renesas DA1453X.
 *
 * A configured pin goes back to the GPIO function. Outputs are push-pull only.
 * @{
 */

/** @brief DA1453X GPIO port. */
struct pbl_gpio_da1453x {
  /** GPIO port. */
  struct pbl_gpio_port port;
  /** Registers. */
  uintptr_t base;
  /** Always-on CRG, a system controller. */
  const struct pbl_syscon *crg_aon;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_gpio_port_ops pbl_gpio_da1453x_port_ops;
/** @endcond */

/**
 * @brief Define the DA1453X GPIO port.
 *
 * @param sym Symbol of the port, a struct pbl_gpio_port.
 * @param _name Name.
 * @param _base Registers.
 * @param _crg_aon Always-on CRG, a system controller.
 * @param _num_pins Number of pins.
 */
#define PBL_GPIO_DA1453X_DEFINE(sym, _name, _base, _crg_aon, _num_pins)                  \
  PBL_DEVICE_STATE_DEFINE(sym);                                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_da1453x, struct pbl_gpio_port, port) = {      \
    .port = PBL_GPIO_PORT_INIT(sym, _name, nullptr, nullptr, &pbl_gpio_da1453x_port_ops, \
                               _num_pins, nullptr),                                      \
    .base = (_base),                                                                     \
    .crg_aon = (_crg_aon),                                                               \
  }

/** @} */
