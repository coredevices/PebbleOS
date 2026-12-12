/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/soc/nordic/psel.h>

/**
 * @defgroup drivers_i2c_nrf5 nRF5 I2C
 * @ingroup drivers_i2c
 * @brief @ref drivers_i2c bus driver for the nRF5 TWIM peripheral.
 *
 * The TWIM issues one write, one read, or a write then a read after a repeated START; writes
 * continued with @ref PBL_I2C_MSG_NOSTART are gathered in a buffer of
 * @ref I2C_NRF5_BOUNCE_BUF_SIZE bytes. Other sequences fail with @c -ENOTSUP.
 *
 * SCL and SDA are configured as open-drain inputs with their wiring flags, e.g. the pull-up, and
 * keep that configuration while the bus is disabled. An instance connects its TWIM interrupt
 * itself, with priority @c CONFIG_I2C_NRF5_IRQ_PRIO:
 *
 * @code{.c}
 * PBL_I2C_NRF5_DEFINE(s_i2c0, "i2c0", 0x40003000,
 *                     PBL_SOC_IRQN_SPI0_SPIM0_SPIS0_TWI0_TWIM0_TWIS0, 400000,
 *                     PBL_GPIO(&dt_gpio0, 25, PBL_GPIO_PULL_UP), PBL_SOC_NRF_PSEL(0, 25),
 *                     PBL_GPIO(&dt_gpio0, 11, PBL_GPIO_PULL_UP), PBL_SOC_NRF_PSEL(0, 11));
 * @endcode
 * @{
 */

/** @brief Longest write made of several messages, which the driver gathers in one buffer. */
#define I2C_NRF5_BOUNCE_BUF_SIZE 16

/** @cond INTERNAL_HIDDEN */
struct pbl_i2c_nrf5_state {
  uint32_t frequency;
  int error;
  bool tx;
  bool rx;
  uint32_t tx_len;
  uint32_t rx_len;
  uint8_t bounce[I2C_NRF5_BOUNCE_BUF_SIZE];
};
/** @endcond */

/** @brief nRF5 I2C bus. */
struct pbl_i2c_nrf5 {
  /** I2C bus. */
  struct pbl_i2c_bus bus;
  /** Driver runtime state. */
  struct pbl_i2c_nrf5_state *state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Bus clock frequency, in Hz. */
  uint32_t clock_hz;
  /** SCL pin. */
  struct pbl_gpio scl;
  /** SCL pin select value. */
  uint32_t scl_psel;
  /** SDA pin. */
  struct pbl_gpio sda;
  /** SDA pin select value. */
  uint32_t sda_psel;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_i2c_bus_ops pbl_i2c_nrf5_ops;
/** @endcond */

/**
 * @brief Define a bus on an nRF5 TWIM instance.
 *
 * @param sym Symbol of the bus, a struct pbl_i2c_bus.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line, a plain number.
 * @param _clock_hz Bus clock frequency: 100000, 250000 or 400000.
 * @param _scl SCL pin, from PBL_GPIO().
 * @param _scl_psel SCL pin select value, from PBL_SOC_NRF_PSEL().
 * @param _sda SDA pin, from PBL_GPIO().
 * @param _sda_psel SDA pin select value, from PBL_SOC_NRF_PSEL().
 */
#define PBL_I2C_NRF5_DEFINE(sym, _name, _base, _irq, _clock_hz, _scl, _scl_psel, _sda, _sda_psel) \
  PBL_I2C_BUS_STATE_DEFINE(sym);                                                                  \
  static struct pbl_i2c_nrf5_state sym##_nrf5_state;                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_i2c_nrf5, struct pbl_i2c_bus, bus){                         \
    .bus = PBL_I2C_BUS_INIT(sym, _name, nullptr, &pbl_i2c_nrf5_ops),                              \
    .state = &sym##_nrf5_state,                                                                   \
    .base = (_base),                                                                              \
    .irq = (_irq),                                                                                \
    .clock_hz = (_clock_hz),                                                                      \
    .scl = _scl,                                                                                  \
    .scl_psel = (_scl_psel),                                                                      \
    .sda = _sda,                                                                                  \
    .sda_psel = (_sda_psel),                                                                      \
  };                                                                                              \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_I2C_NRF5_IRQ_PRIO, pbl_i2c_nrf5_irq_handler, &sym##_inst, 0)

/**
 * @brief TWIM interrupt handler, connected by PBL_I2C_NRF5_DEFINE().
 *
 * @param i2c Bus.
 */
void pbl_i2c_nrf5_irq_handler(const struct pbl_i2c_nrf5 *i2c);

/** @} */
