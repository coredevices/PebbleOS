/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/i2c/driver.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_i2c_dw Synopsys DesignWare I2C
 * @ingroup drivers_i2c
 * @brief @ref drivers_i2c bus driver for the Synopsys DesignWare APB I2C controller.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_i2c_dw_state {
  struct pbl_i2c_msg *msgs;
  uint8_t num_msgs;
  uint8_t tx_idx;
  uint32_t tx_pos;
  uint8_t rx_idx;
  uint32_t rx_pos;
  uint32_t rx_outstanding;
  uint16_t hcnt;
  uint16_t lcnt;
  uint16_t sda_hold;
  uint16_t tar;
  uint8_t spklen;
  uint8_t tx_fifo_depth;
  uint8_t rx_fifo_depth;
  bool enabled;
  bool tx_done;
  bool stop_seen;
};
/** @endcond */

/** @brief Synopsys DesignWare APB I2C bus. */
struct pbl_i2c_dw {
  /** I2C bus. */
  struct pbl_i2c_bus bus;
  /** Driver runtime state. */
  struct pbl_i2c_dw_state *state;
  /** Pin configuration. */
  struct pbl_pinctrl pinctrl;
  /** Controller clock. */
  struct pbl_clk clk;
  /** Optional reset line, or empty. */
  struct pbl_reset rst;
  /** Registers. */
  uintptr_t base;
  /** Bus clock frequency, in Hz. */
  uint32_t clock_hz;
  /** SCL falling time, in ns, or 0 for the I2C spec default. */
  uint32_t scl_fall_ns;
  /** SDA hold time, in ns, or 0 for the I2C spec default. */
  uint32_t sda_hold_ns;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Fixed FIFO depth, or 0 to read IC_COMP_PARAM_1. */
  uint8_t fifo_depth;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_i2c_bus_ops pbl_i2c_dw_ops;
void pbl_i2c_dw_irq_handler(const struct pbl_i2c_dw *i2c);
/** @endcond */

/**
 * @brief Define a bus on a Synopsys DesignWare APB I2C controller.
 *
 * @param sym Symbol of the bus, a struct pbl_i2c_bus.
 * @param _name Name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _clk Controller clock, from PBL_CLK().
 * @param _clock_hz Bus clock frequency, in Hz.
 * @param _scl_fall_ns SCL falling time, in ns, or 0 for the I2C spec default.
 * @param _sda_hold_ns SDA hold time, in ns, or 0 for the I2C spec default.
 * @param _fifo_depth Fixed FIFO depth, or 0 to read IC_COMP_PARAM_1.
 * @param _pinctrl Default pin control state, or NULL.
 * @param _rst Reset line, from PBL_RESET(), or empty initializer.
 */
#define PBL_I2C_DW_DEFINE(sym, _name, _base, _irq, _clk, _clock_hz, _scl_fall_ns, _sda_hold_ns, \
                          _fifo_depth, _pinctrl, _rst)                                          \
  PBL_I2C_BUS_STATE_DEFINE(sym);                                                                \
  static struct pbl_i2c_dw_state sym##_dw_state;                                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_i2c_dw, struct pbl_i2c_bus, bus){                         \
    .bus = PBL_I2C_BUS_INIT(sym, _name, nullptr, &pbl_i2c_dw_ops),                              \
    .state = &sym##_dw_state,                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                               \
    .clk = _clk,                                                                                \
    .rst = _rst,                                                                                \
    .base = (_base),                                                                            \
    .clock_hz = (_clock_hz),                                                                    \
    .scl_fall_ns = (_scl_fall_ns),                                                              \
    .sda_hold_ns = (_sda_hold_ns),                                                              \
    .irq = (_irq),                                                                              \
    .fifo_depth = (_fifo_depth),                                                                \
  };                                                                                            \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_I2C_DW_IRQ_PRIO, pbl_i2c_dw_irq_handler, &sym##_inst, 0)

/** @} */
