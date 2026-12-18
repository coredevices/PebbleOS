/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio/driver.h>

/**
 * @defgroup drivers_gpio_gd32_afio GD32 AFIO GPIO
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio ports of the GigaDevice GD32 SoCs whose alternate functions the AFIO
 * remaps.
 *
 * The pins do not interrupt.
 * @{
 */

/** @brief GD32 GPIO port. */
struct pbl_gpio_gd32_afio {
  /** GPIO port. */
  struct pbl_gpio_port port;
  /** Registers. */
  uintptr_t base;
  /** Port clock. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_gpio_port_ops pbl_gpio_gd32_afio_ops;
int pbl_gpio_gd32_afio_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a GD32 GPIO port.
 *
 * @param sym Symbol of the port, a struct pbl_gpio_port.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Port clock, from PBL_CLK().
 */
#define PBL_GPIO_GD32_AFIO_DEFINE(sym, _name, _base, _clk)                            \
  PBL_DEVICE_STATE_DEFINE(sym);                                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_gd32_afio, struct pbl_gpio_port, port) = { \
    .port = PBL_GPIO_PORT_INIT(sym, _name, pbl_gpio_gd32_afio_init, nullptr,          \
                               &pbl_gpio_gd32_afio_ops, 16, nullptr),                 \
    .base = (_base),                                                                  \
    .clk = _clk,                                                                      \
  }

/** @} */
