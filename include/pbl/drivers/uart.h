/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_uart UART
 * @ingroup drivers
 * @brief Serial port class.
 *
 * A serial port is a struct pbl_uart device. It starts with the baud rate the board gives, 8 data
 * bits, no parity, one stop bit and no flow control. Bytes are sent polled, and received bytes
 * are handed to a callback, one at a time, from the port's interrupt while reception is enabled:
 *
 * @code{.c}
 * static void prv_rx(const struct pbl_uart *uart, uint8_t c, void *arg) {
 *   // interrupt context; may call pbl_uart_rx_disable() to hold further bytes back
 * }
 *
 * const struct pbl_uart_config cfg = {.baudrate = 115200};
 *
 * ret = pbl_uart_configure(CONSOLE_UART, &cfg);
 * ret = pbl_uart_rx_enable(CONSOLE_UART, prv_rx, nullptr);
 *
 * pbl_uart_poll_out(CONSOLE_UART, 'A');
 * pbl_uart_flush(CONSOLE_UART);
 * @endcode
 *
 * A port can also serve as an early console, before the device model is initialized:
 * pbl_uart_early_init() sets it up for polled transmission only, and the device init takes over
 * with the same line settings.
 *
 * The port may keep the SoC out of its deepest sleep states while reception is enabled. Calls
 * may be made from interrupt context. They return 0 or a negative errno: @c -ENODEV if the port
 * is not ready and @c -ENOTSUP for line settings it does not support.
 * @{
 */

/** @brief Parity. */
enum pbl_uart_parity {
  /** No parity bit. */
  PBL_UART_PARITY_NONE,
  /** Odd parity. */
  PBL_UART_PARITY_ODD,
  /** Even parity. */
  PBL_UART_PARITY_EVEN,
};

/** @brief Flow control. */
enum pbl_uart_flow_ctrl {
  /** None. */
  PBL_UART_FLOW_CTRL_NONE,
  /** RTS and CTS lines. */
  PBL_UART_FLOW_CTRL_RTS_CTS,
};

/** @brief Line settings. */
struct pbl_uart_config {
  /** Baud rate, in bits per second. */
  uint32_t baudrate;
  /** Parity. */
  enum pbl_uart_parity parity;
  /** Flow control. */
  enum pbl_uart_flow_ctrl flow_ctrl;
};

struct pbl_uart;

/**
 * @brief Receive callback, called from the port's interrupt for each received byte.
 *
 * @param uart Port.
 * @param c Byte.
 * @param arg Callback argument.
 */
typedef void (*pbl_uart_rx_callback_t)(const struct pbl_uart *uart, uint8_t c, void *arg);

/** @brief The board's console port. */
extern const struct pbl_uart *const CONSOLE_UART;

/** @brief The board's port to the host of the QEMU serial protocol. */
extern const struct pbl_uart *const QEMU_UART;

/** @brief The board's Bluetooth HCI port, with @c CONFIG_NIMBLE_HCI_UART. */
extern const struct pbl_uart *const BT_HCI_UART;

/**
 * @brief Set a port up as an early console, for polled transmission before its device init.
 *
 * @param uart Port.
 * @param cfg Line settings, kept once the device init takes over.
 * @return 0, -ENOTSUP if the port has no early mode, or another negative errno.
 */
int pbl_uart_early_init(const struct pbl_uart *uart, const struct pbl_uart_config *cfg);

/**
 * @brief Apply line settings.
 *
 * @param uart Port.
 * @param cfg Line settings.
 * @return 0 or a negative errno.
 */
int pbl_uart_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg);

/**
 * @brief Get the line settings.
 *
 * @param uart Port.
 * @param[out] cfg Line settings.
 * @return 0 or a negative errno.
 */
int pbl_uart_config_get(const struct pbl_uart *uart, struct pbl_uart_config *cfg);

/**
 * @brief Send a byte, waiting for room. Does nothing if the port is neither ready nor an early
 * console.
 *
 * @param uart Port.
 * @param c Byte.
 */
void pbl_uart_poll_out(const struct pbl_uart *uart, uint8_t c);

/**
 * @brief Wait until the bytes sent have left the port.
 *
 * @param uart Port.
 */
void pbl_uart_flush(const struct pbl_uart *uart);

/**
 * @brief Enable reception.
 *
 * Bytes are handed to @p cb until pbl_uart_rx_disable() is called. Enabling it again replaces
 * the callback.
 *
 * @param uart Port.
 * @param cb Receive callback.
 * @param arg Callback argument.
 * @return 0 or a negative errno.
 */
int pbl_uart_rx_enable(const struct pbl_uart *uart, pbl_uart_rx_callback_t cb, void *arg);

/**
 * @brief Disable reception. Bytes the port does not hold back are lost.
 *
 * @param uart Port.
 * @return 0 or a negative errno.
 */
int pbl_uart_rx_disable(const struct pbl_uart *uart);

/** @} */
