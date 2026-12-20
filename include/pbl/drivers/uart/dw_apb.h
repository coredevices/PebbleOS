/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_uart_dw_apb DesignWare APB UART
 * @ingroup drivers_uart
 * @brief @ref drivers_uart driver for the Synopsys DesignWare APB UART, a 16550 with FIFOs.
 *
 * The fractional part of the divisor is used where the block has one.
 * @{
 */

/** @brief DesignWare APB serial port. */
struct pbl_uart_dw_apb {
  /** Serial port. */
  struct pbl_uart uart;
  /** Registers. */
  uintptr_t base;
  /** Register stride, log2 of bytes. */
  uint8_t reg_shift;
  /** Register access width, in bytes. */
  uint8_t io_width;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Baud clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_uart_ops pbl_uart_dw_apb_ops;
/** @endcond */

/**
 * @brief Define a serial port on a DesignWare APB UART.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _reg_shift Register stride, log2 of bytes.
 * @param _io_width Register access width, 1, 2 or 4 bytes.
 * @param _irq Interrupt line.
 * @param _clk Baud clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state, or NULL.
 */
#define PBL_UART_DW_APB_DEFINE(sym, _name, _base, _reg_shift, _io_width, _irq, _clk, _baudrate,    \
                               _pinctrl)                                                           \
  PBL_UART_STATE_DEFINE(sym);                                                                      \
  PBL_DEVICE_INSTANCE(sym, struct pbl_uart_dw_apb, struct pbl_uart, uart) = {                      \
    .uart = PBL_UART_INIT(sym, _name, nullptr, &pbl_uart_dw_apb_ops, _baudrate),                   \
    .base = (_base),                                                                               \
    .reg_shift = (_reg_shift),                                                                     \
    .io_width = (_io_width),                                                                       \
    .irq = (_irq),                                                                                 \
    .clk = _clk,                                                                                   \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_UART_DW_APB_IRQ_PRIO, pbl_uart_dw_apb_irq_handler, &sym##_inst, \
                      0)

/**
 * @brief Port interrupt handler, connected by PBL_UART_DW_APB_DEFINE().
 *
 * @param uart Port.
 */
void pbl_uart_dw_apb_irq_handler(const struct pbl_uart_dw_apb *uart);

/** @} */
