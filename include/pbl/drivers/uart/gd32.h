/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_uart_gd32 GD32 USART
 * @ingroup drivers_uart
 * @brief @ref drivers_uart driver for the USARTs and UARTs of the GigaDevice GD32 SoCs, in
 * asynchronous mode.
 * @{
 */

/** @brief GD32 serial port. */
struct pbl_uart_gd32 {
  /** Serial port. */
  struct pbl_uart uart;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Whether it has the RTS and CTS lines: the USARTs do, the UARTs do not. */
  bool flow_ctrl;
  /** USART clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_uart_ops pbl_uart_gd32_ops;
/** @endcond */

/**
 * @brief Define a serial port on a GD32 USART.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _flow_ctrl Whether it has the RTS and CTS lines.
 * @param _clk USART clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state, or NULL.
 */
#define PBL_UART_GD32_DEFINE(sym, _name, _base, _irq, _flow_ctrl, _clk, _baudrate, _pinctrl) \
  PBL_UART_STATE_DEFINE(sym);                                                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_uart_gd32, struct pbl_uart, uart) = {                  \
    .uart = PBL_UART_INIT(sym, _name, nullptr, &pbl_uart_gd32_ops, _baudrate),               \
    .base = (_base),                                                                         \
    .irq = (_irq),                                                                           \
    .flow_ctrl = (_flow_ctrl),                                                               \
    .clk = _clk,                                                                             \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                            \
  };                                                                                         \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_UART_GD32_IRQ_PRIO, pbl_uart_gd32_irq_handler, &sym##_inst, 0)

/**
 * @brief USART interrupt handler, connected by PBL_UART_GD32_DEFINE().
 *
 * @param uart Port.
 */
void pbl_uart_gd32_irq_handler(const struct pbl_uart_gd32 *uart);

/** @} */
