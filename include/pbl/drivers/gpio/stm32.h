/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/hwspinlock.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_gpio_stm32 STM32
 * @ingroup drivers_gpio
 * @brief @ref drivers_gpio driver for the STM32 GPIO ports.
 *
 * A port is a gpio-controller child of the pin controller, with its own registers and clock,
 * which it keeps ungated. A pin taken as a GPIO leaves the function the pin controller gave it.
 *
 * Each port is also the interrupt controller of its pins, on edges, through the EXTI its pin
 * controller names as interrupt parent: line n serves pin n of one port at a time, selected in
 * the block the pin controller names for that: SYSCFG, or the EXTI itself. A line another port
 * holds is busy.
 * @{
 */

/** @brief STM32 GPIO port. */
struct pbl_gpio_stm32 {
  /** GPIO port. */
  struct pbl_gpio_port port;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
  /** EXTI. */
  const struct pbl_intc *exti;
  /** Registers of the block routing the lines: SYSCFG, or the EXTI. */
  uintptr_t syscfg;
  /** Offset of its first register selecting the port of the lines. */
  uint16_t exticr;
  /** Mask of the field of a line in them. */
  uint8_t exticr_mask;
  /** Clock of that block, if it has one. */
  struct pbl_clk syscfg_clk;
#ifdef CONFIG_HWSPINLOCK
  /** Lock of the port registers and of their routing in the SYSCFG, shared with the other cores. */
  struct pbl_hwspinlock hwlock;
#endif
  /** Supply of the pins of the port the SoC isolates until it is declared valid, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_gpio_stm32_intc {
  struct pbl_intc intc;
  const struct pbl_gpio_stm32 *port;
};

extern const struct pbl_gpio_port_ops pbl_gpio_stm32_ops;
extern const struct pbl_intc_ops pbl_gpio_stm32_intc_ops;
int pbl_gpio_stm32_init(const struct pbl_device *dev);

// The state of the EXTI lines, which the ports share, a line serving one of them at a time
extern struct pbl_intc_line pbl_gpio_stm32_intc_lines[16];
extern uint32_t pbl_gpio_stm32_intc_enabled[1];
extern const struct pbl_intc *pbl_gpio_stm32_intc_owners[16];
/** @endcond */

/** @cond INTERNAL_HIDDEN */
#ifdef CONFIG_HWSPINLOCK
#define PBL_GPIO_STM32_HWLOCK(...) .hwlock = __VA_ARGS__,
#else
#define PBL_GPIO_STM32_HWLOCK(...)
#endif
/** @endcond */

/**
 * @brief Define an STM32 GPIO port.
 *
 * @param sym Symbol of the port, its interrupt controller being @c sym_intc.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 * @param _exti EXTI.
 * @param _syscfg Registers of the block routing the lines to the ports: SYSCFG, or the EXTI.
 * @param _exticr Offset of its first register selecting the port of the lines.
 * @param _exticr_mask Mask of the field of a line in them.
 * @param _syscfg_clk Clock of that block, from PBL_CLK(), or PBL_CLK_NONE.
 * @param _hwlock Lock of the port registers, from PBL_HWSPINLOCK(), or PBL_HWSPINLOCK_NONE.
 * @param _supply Supply of the pins of the port the SoC isolates until declared valid, or NULL.
 */
#define PBL_GPIO_STM32_DEFINE(sym, _name, _base, _clk, _exti, _syscfg, _exticr, _exticr_mask,     \
                              _syscfg_clk, _hwlock, _supply)                                      \
  extern const struct pbl_intc sym##_intc;                                                        \
  extern const struct pbl_gpio_stm32 sym##_inst;                                                  \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_STATE_DEFINE(sym##_intc);                                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_gpio_stm32, struct pbl_gpio_port, port) = {                 \
    .port = PBL_GPIO_PORT_INIT(sym, _name, pbl_gpio_stm32_init, nullptr, &pbl_gpio_stm32_ops, 16, \
                               &sym##_intc),                                                      \
    .base = (_base),                                                                              \
    .clk = _clk,                                                                                  \
    .exti = (_exti),                                                                              \
    .syscfg = (_syscfg),                                                                          \
    .exticr = (_exticr),                                                                          \
    .exticr_mask = (_exticr_mask),                                                                \
    .syscfg_clk = _syscfg_clk,                                                                    \
    .supply = (_supply),                                                                          \
    PBL_GPIO_STM32_HWLOCK(_hwlock)                                                                \
  };                                                                                              \
  PBL_DEVICE_INSTANCE(sym##_intc, struct pbl_gpio_stm32_intc, struct pbl_intc, intc) = {          \
    .intc = PBL_INTC_INIT_LINES(sym##_intc, _name "_intc", nullptr, &sym##_inst.port.dev,         \
                                &pbl_gpio_stm32_intc_ops, pbl_gpio_stm32_intc_lines,              \
                                pbl_gpio_stm32_intc_enabled, pbl_gpio_stm32_intc_owners),         \
    .port = &sym##_inst,                                                                          \
  }

/** @} */
