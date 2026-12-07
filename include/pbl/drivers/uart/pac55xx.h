/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_uart_pac55xx PAC55XX USART
 * @ingroup drivers_uart
 * @brief @ref drivers_uart driver for the USARTs of the Qorvo PAC55XX, in UART mode.
 * @{
 */

/** @brief PAC55XX serial port. */
struct pbl_uart_pac55xx {
  /** Serial port. */
  struct pbl_uart uart;
  /** Registers. */
  uintptr_t base;
  /** SCC registers. */
  uintptr_t scc;
  /** Bit of the USART's mode in the SCC CCSCTL register. */
  uint8_t mode_bit;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** USART clock, PCLK. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_uart_ops pbl_uart_pac55xx_ops;
/** @endcond */

/**
 * @brief Define a serial port on a PAC55XX USART.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _scc SCC registers.
 * @param _mode_bit Bit of the USART's mode in the SCC CCSCTL register.
 * @param _irq Interrupt line.
 * @param _clk USART clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state, or NULL.
 */
#define PBL_UART_PAC55XX_DEFINE(sym, _name, _base, _scc, _mode_bit, _irq, _clk, _baudrate, \
                                _pinctrl)                                                  \
  PBL_UART_STATE_DEFINE(sym);                                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_uart_pac55xx, struct pbl_uart, uart){                \
    .uart = PBL_UART_INIT(sym, _name, nullptr, &pbl_uart_pac55xx_ops, _baudrate),          \
    .base = (_base),                                                                       \
    .scc = (_scc),                                                                         \
    .mode_bit = (_mode_bit),                                                               \
    .irq = (_irq),                                                                         \
    .clk = _clk,                                                                           \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                          \
  };                                                                                       \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_UART_PAC55XX_IRQ_PRIO, pbl_uart_pac55xx_irq_handler,    \
                      &sym##_inst, 0)

/**
 * @brief USART interrupt handler, connected by PBL_UART_PAC55XX_DEFINE().
 *
 * @param uart Port.
 */
void pbl_uart_pac55xx_irq_handler(const struct pbl_uart_pac55xx *uart);

/** @} */
