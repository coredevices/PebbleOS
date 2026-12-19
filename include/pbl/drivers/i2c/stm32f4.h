/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c/driver.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_i2c_stm32f4 STM32F4 I2C
 * @ingroup drivers_i2c
 * @brief @ref drivers_i2c bus on an STM32F4 I2C controller, or one alike of the GD32E507, in master
 * mode.
 *
 * Standard mode up to 100 kHz, fast mode up to 400 kHz, from a bus clock of at least 2 MHz, or
 * 4 MHz for fast mode. A byte moves per interrupt. With the SCL and SDA pins as GPIOs too, the
 * driver frees a bus a device holds, at init and after a transfer times out.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_i2c_stm32f4_state {
  struct pbl_i2c_msg *msgs;
  uint8_t num_msgs;
  // Message and byte the transfer is at, and the end of the segment it is in
  uint8_t idx;
  uint8_t seg_end;
  uint32_t pos;
  // Bytes left in the segment, and moved since it started
  uint32_t left;
  uint32_t moved;
  uint16_t addr;
  bool read;
  // Stop, which stops the bus clock, is kept off while a transfer runs
  bool stop_blocked;
  int error;
  uint32_t cr2;
  uint32_t ccr;
  uint32_t trise;
};
/** @endcond */

/** @brief STM32F4 I2C bus. */
struct pbl_i2c_stm32f4 {
  /** Bus. */
  struct pbl_i2c_bus bus;
  /** Driver runtime state. */
  struct pbl_i2c_stm32f4_state *state;
  /** SCL and SDA pins. */
  struct pbl_pinctrl pinctrl;
  /** SCL and SDA as GPIOs, to free the bus, or PBL_GPIO_NONE. */
  struct pbl_gpio scl;
  struct pbl_gpio sda;
  /** Clock. */
  struct pbl_clk clk;
  /** Registers. */
  uintptr_t base;
  /** Bus clock frequency, in Hz. */
  uint32_t clock_hz;
  /** Event interrupt. */
  pbl_irq_t irq_ev;
  /** Error interrupt. */
  pbl_irq_t irq_er;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_i2c_bus_ops pbl_i2c_stm32f4_ops;
void pbl_i2c_stm32f4_irq_handler(const struct pbl_i2c_stm32f4 *i2c);
/** @endcond */

/**
 * @brief Define an STM32F4 I2C bus.
 *
 * @param sym Symbol of the bus.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq_ev Event interrupt.
 * @param _irq_er Error interrupt.
 * @param _clk Clock, from PBL_CLK().
 * @param _clock_hz Bus clock frequency, in Hz.
 * @param _pinctrl Default pin control state.
 * @param _scl SCL as a GPIO, from PBL_GPIO(), or PBL_GPIO_NONE.
 * @param _sda SDA as a GPIO, from PBL_GPIO(), or PBL_GPIO_NONE.
 */
#define PBL_I2C_STM32F4_DEFINE(sym, _name, _base, _irq_ev, _irq_er, _clk, _clock_hz, _pinctrl, \
                               _scl, _sda)                                                     \
  PBL_I2C_BUS_STATE_DEFINE(sym);                                                               \
  static struct pbl_i2c_stm32f4_state sym##_stm32f4_state;                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_i2c_stm32f4, struct pbl_i2c_bus, bus) = {                \
    .bus = PBL_I2C_BUS_INIT(sym, _name, nullptr, &pbl_i2c_stm32f4_ops),                        \
    .state = &sym##_stm32f4_state,                                                             \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                              \
    .scl = _scl,                                                                               \
    .sda = _sda,                                                                               \
    .clk = _clk,                                                                               \
    .base = (_base),                                                                           \
    .clock_hz = (_clock_hz),                                                                   \
    .irq_ev = (_irq_ev),                                                                       \
    .irq_er = (_irq_er),                                                                       \
  };                                                                                           \
  PBL_IRQ_CONNECT_NUM(_irq_ev, CONFIG_I2C_STM32F4_IRQ_PRIO, pbl_i2c_stm32f4_irq_handler,       \
                      &sym##_inst, 0);                                                         \
  PBL_IRQ_CONNECT_NUM(_irq_er, CONFIG_I2C_STM32F4_IRQ_PRIO, pbl_i2c_stm32f4_irq_handler,       \
                      &sym##_inst, 0)

/** @} */
