/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_uart_pl011 Arm PL011
 * @ingroup drivers_uart
 * @brief @ref drivers_uart driver for the Arm PrimeCell PL011 UART.
 * @{
 */

/** @brief PL011 serial port. */
struct pbl_uart_pl011 {
  /** Serial port. */
  struct pbl_uart uart;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** UART clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
  /** Optional reset line (empty when unused). */
  struct pbl_reset rst;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_uart_ops pbl_uart_pl011_ops;
/** @endcond */

/**
 * @brief Define a serial port on an Arm PL011 UART.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk UART clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state, or NULL.
 * @param _rst Reset line, from PBL_RESET(), or empty initializer.
 */
#define PBL_UART_PL011_DEFINE(sym, _name, _base, _irq, _clk, _baudrate, _pinctrl, _rst) \
  PBL_UART_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_uart_pl011, struct pbl_uart, uart){               \
    .uart = PBL_UART_INIT(sym, _name, nullptr, &pbl_uart_pl011_ops, _baudrate),         \
    .base = (_base),                                                                    \
    .irq = (_irq),                                                                      \
    .clk = _clk,                                                                        \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                       \
    .rst = _rst,                                                                        \
  };                                                                                    \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_UART_PL011_IRQ_PRIO, pbl_uart_pl011_irq_handler, &sym##_inst, 0)

/**
 * @brief PL011 interrupt handler, connected by PBL_UART_PL011_DEFINE().
 *
 * @param uart Port.
 */
void pbl_uart_pl011_irq_handler(const struct pbl_uart_pl011 *uart);

/** @} */
