/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/types.h>

/**
 * @defgroup drivers_uart UART
 * @ingroup drivers
 * @brief Serial port class.
 *
 * A serial port is a struct pbl_uart device. It starts with the baud rate the board gives, 8 data
 * bits, no parity, one stop bit and no flow control. Bytes written are queued in the port's
 * transmit buffer for its interrupt to send, and a thread waits only for room there. Received
 * bytes are handed to a callback, one at a time, from the port's interrupt while reception is
 * enabled:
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
 * ret = pbl_uart_write(CONSOLE_UART, "hello\r\n", 7, PBL_FOREVER);
 * @endcode
 *
 * Where it cannot wait, in an interrupt, with interrupts or the scheduler locked, a write is
 * queued whole: without room, the oldest queued bytes are sent polled until it fits. A write
 * longer than the buffer goes out polled after what is queued. Code that stops the system calls
 * pbl_uart_flush() first, and from then on sends with pbl_uart_poll_out().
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

/**
 * @brief Called, from an interrupt, when the peer of a suspended port asks to send.
 *
 * @param uart Port.
 * @param arg Callback argument.
 */
typedef void (*pbl_uart_wake_callback_t)(const struct pbl_uart *uart, void *arg);

/** @brief The board's console port. */
extern const struct pbl_uart *const CONSOLE_UART;

/** @brief The board's port to the host of the QEMU serial protocol. */
extern const struct pbl_uart *const QEMU_UART;

/** @brief The board's port to a host Bluetooth controller, with @c CONFIG_BT_HCI_UART. */
extern const struct pbl_uart *const BT_HCI_UART;

/** @brief The board's port to an external Bluetooth host, H4 to the board's controller. */
extern const struct pbl_uart *const BT_HCI_HOST_UART;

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
 * @brief Send a byte polled, after the bytes queued. Does nothing if the port is neither ready
 * nor an early console.
 *
 * For code that cannot rely on the port's interrupt, as it stops the system; others send with
 * pbl_uart_write().
 *
 * @param uart Port.
 * @param c Byte.
 */
void pbl_uart_poll_out(const struct pbl_uart *uart, uint8_t c);

/**
 * @brief Wait until the bytes sent have left the port.
 *
 * A thread that can wait sleeps until the port has sent what is queued, with interrupts enabled
 * throughout; elsewhere the queued bytes are sent polled.
 *
 * @param uart Port.
 */
void pbl_uart_flush(const struct pbl_uart *uart);

/**
 * @brief Send bytes.
 *
 * Queues them in the transmit buffer, waiting up to @p timeout for room each time it is full.
 * Threads write in turns: the bytes of a write stay together, but for those of writes that could
 * not wait, and @p timeout also bounds the wait for a turn.
 * Where waiting is not possible, queues them whole, sending the oldest queued bytes polled to
 * make room. An early console sends them polled.
 *
 * @param uart Port.
 * @param data Bytes.
 * @param len Number of bytes.
 * @param timeout How long to wait for a turn, and for room.
 * @return Number of bytes queued or sent, @c -ETIMEDOUT if none could be queued in time, or another
 * negative errno.
 */
int pbl_uart_write(const struct pbl_uart *uart, const void *data, size_t len,
                   pbl_timeout_t timeout);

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

/**
 * @brief Suspend reception until the peer asks to send.
 *
 * The port deasserts RTS, so that its peer holds what it sends, and stops receiving, which lets
 * the system reach the idle states receiving keeps it out of. A peer that has data to send then
 * signals on CTS, which calls @p cb; pbl_uart_rx_resume() receives again. Reception must be
 * enabled, with RTS/CTS flow control, and no byte on its way.
 *
 * @param uart Port.
 * @param cb Wake-up callback.
 * @param arg Callback argument.
 * @return 0, @c -EBUSY if a byte came in meanwhile, which is then received, @c -ENOTSUP if the
 * port cannot be woken by its peer, or another negative errno.
 */
int pbl_uart_rx_suspend(const struct pbl_uart *uart, pbl_uart_wake_callback_t cb, void *arg);

/**
 * @brief Resume reception suspended by pbl_uart_rx_suspend(), and assert RTS again.
 *
 * Does nothing on a port that is not suspended.
 *
 * @param uart Port.
 * @return 0 or a negative errno.
 */
int pbl_uart_rx_resume(const struct pbl_uart *uart);

/** @} */
