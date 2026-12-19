/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/intc/driver.h>

/**
 * @defgroup drivers_gpio_gd32_afio GD32 AFIO GPIO
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio ports of the GigaDevice GD32 SoCs whose alternate functions the AFIO
 * remaps.
 *
 * Each port is also the interrupt controller of its pins, on edges, through the EXTI its pin
 * controller names as interrupt parent: line n serves pin n of one port at a time, which the AFIO
 * selects. A line another port holds is busy.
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
  /** EXTI. */
  const struct pbl_intc *exti;
  /** AFIO registers. */
  uintptr_t afio;
  /** AFIO clock. */
  struct pbl_clk afio_clk;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_gpio_gd32_afio_intc {
  struct pbl_intc intc;
  const struct pbl_gpio_gd32_afio *port;
};

extern const struct pbl_gpio_port_ops pbl_gpio_gd32_afio_ops;
extern const struct pbl_intc_ops pbl_gpio_gd32_afio_intc_ops;
int pbl_gpio_gd32_afio_init(const struct pbl_device *dev);

// The state of the EXTI lines, which the ports share, a line serving one of them at a time
extern struct pbl_intc_line pbl_gpio_gd32_afio_intc_lines[16];
extern uint32_t pbl_gpio_gd32_afio_intc_enabled[1];
extern const struct pbl_intc *pbl_gpio_gd32_afio_intc_owners[16];
/** @endcond */

/**
 * @brief Define a GD32 GPIO port.
 *
 * @param sym Symbol of the port, its interrupt controller being @c sym_intc.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Port clock, from PBL_CLK().
 * @param _exti EXTI.
 * @param _afio AFIO registers.
 * @param _afio_clk AFIO clock, from PBL_CLK().
 */
#define PBL_GPIO_GD32_AFIO_DEFINE(sym, _name, _base, _clk, _exti, _afio, _afio_clk)               \
  extern const struct pbl_intc sym##_intc;                                                        \
  extern const struct pbl_gpio_gd32_afio sym##_inst;                                              \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_STATE_DEFINE(sym##_intc);                                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_gd32_afio, struct pbl_gpio_port, port) = {             \
    .port = PBL_GPIO_PORT_INIT(sym, _name, pbl_gpio_gd32_afio_init, nullptr,                      \
                               &pbl_gpio_gd32_afio_ops, 16, &sym##_intc),                         \
    .base = (_base),                                                                              \
    .clk = _clk,                                                                                  \
    .exti = (_exti),                                                                              \
    .afio = (_afio),                                                                              \
    .afio_clk = _afio_clk,                                                                        \
  };                                                                                              \
  PBL_DEVICE_INSTANCE(sym##_intc, struct pbl_gpio_gd32_afio_intc, struct pbl_intc, intc) = {      \
    .intc = PBL_INTC_INIT_LINES(sym##_intc, _name "_intc", nullptr, &sym##_inst.port.dev,         \
                                &pbl_gpio_gd32_afio_intc_ops, pbl_gpio_gd32_afio_intc_lines,      \
                                pbl_gpio_gd32_afio_intc_enabled, pbl_gpio_gd32_afio_intc_owners), \
    .port = &sym##_inst,                                                                          \
  }

/** @} */
