/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/uart.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_uart_driver Serial port drivers
 * @ingroup drivers_uart
 * @brief Interface for serial port drivers.
 *
 * A driver embeds a struct pbl_uart in its instance, sets it up with PBL_UART_STATE_DEFINE() and
 * PBL_UART_INIT(), and implements the struct pbl_uart_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_uart_state {
  struct pbl_uart_config cfg;
  pbl_uart_rx_callback_t rx_cb;
  void *rx_arg;
  atomic_bool rx_enabled;
  bool rx_suspended;
  pbl_uart_wake_callback_t wake_cb;
  void *wake_arg;
  bool early;
  size_t tx_tail;
  size_t tx_len;
  bool tx_busy;
  bool tx_waiting;
  struct pbl_mutex tx_lock;
  struct pbl_sem tx_room;
  struct pbl_sem tx_drained;
};
/** @endcond */

/**
 * @brief Port driver operations.
 *
 * Called with interrupts locked, except init(), and flush() when the caller is a thread that
 * can wait.
 *
 * A driver sends from the transmit buffer of the port: once tx_start() is called it takes bytes
 * with pbl_uart_tx_claim(), from its interrupt, reports them taken with pbl_uart_tx_done() and,
 * once the buffer is empty, calls pbl_uart_tx_idle(). A port that takes bytes without making
 * the writer wait, such as an emulated one, uses pbl_uart_tx_start_polled() as its tx_start().
 */
struct pbl_uart_ops {
  /** Set the port up. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_uart *uart);
  /**
   * Optional. Set the port up for polled transmission, before the device model is initialized.
   * Returns 0 or a negative errno. Without it, the port sends nothing until its device is ready.
   */
  int (*early_init)(const struct pbl_uart *uart);
  /** Apply line settings. Returns 0 or a negative errno. */
  int (*configure)(const struct pbl_uart *uart, const struct pbl_uart_config *cfg);
  /** Send a byte, waiting for room. Not called between tx_start() and tx_stop(). */
  void (*poll_out)(const struct pbl_uart *uart, uint8_t c);
  /** Optional. Wait until the bytes the port took have left it. */
  void (*flush)(const struct pbl_uart *uart);
  /** Bytes were queued: send them from the interrupt. Also called while sending. */
  void (*tx_start)(const struct pbl_uart *uart);
  /**
   * Stop sending from the buffer, having reported with pbl_uart_tx_done() what the port took.
   * Bytes the port holds may still be going out. Optional for a port that sends all that is
   * queued within tx_start().
   */
  void (*tx_stop)(const struct pbl_uart *uart);
  /**
   * Start reception, handing bytes to pbl_uart_receive(). Returns 0 or a negative errno. May be
   * called from the port's interrupt.
   */
  int (*rx_enable)(const struct pbl_uart *uart);
  /** Stop reception. May be called from the port's interrupt. */
  void (*rx_disable)(const struct pbl_uart *uart);
  /**
   * Optional. Deassert RTS, stop reception and arm the wake-up on CTS, on which the driver calls
   * pbl_uart_wake(). Returns 0 or a negative errno.
   */
  int (*rx_suspend)(const struct pbl_uart *uart);
  /**
   * Disarm the wake-up, receive again and assert RTS. Returns 0 or a negative errno. Needed with
   * rx_suspend().
   */
  int (*rx_resume)(const struct pbl_uart *uart);
};

/** @brief A serial port. */
struct pbl_uart {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_uart_ops *ops;
  /** Runtime state. */
  struct pbl_uart_state *state;
  /** Transmit buffer. */
  uint8_t *tx_buf;
  /** Size of the transmit buffer in bytes. */
  size_t tx_size;
  /** Initial baud rate, in bits per second. */
  uint32_t baudrate;
};

/**
 * @brief Define the class state of port @p sym, for the @c PBL_UART_*_DEFINE() macro of a driver.
 *
 * @param sym Symbol of the port instance.
 */
#define PBL_UART_STATE_DEFINE(sym)                           \
  PBL_DEVICE_STATE_DEFINE(sym);                              \
  static uint8_t sym##_uart_tx_buf[CONFIG_UART_TX_BUF_SIZE]; \
  static struct pbl_uart_state sym##_uart_state

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_uart_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_uart of port @p sym.
 *
 * @param sym Symbol of the port instance, with its state defined by PBL_UART_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _baudrate Initial baud rate, in bits per second.
 */
#define PBL_UART_INIT(sym, _name, _parent, _ops, _baudrate)                                \
  {                                                                                        \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_uart_dev_init, _parent, &pbl_uart_class), \
    .ops = (_ops),                                                                         \
    .state = &sym##_uart_state,                                                            \
    .tx_buf = sym##_uart_tx_buf,                                                           \
    .tx_size = sizeof(sym##_uart_tx_buf),                                                  \
    .baudrate = (_baudrate),                                                               \
  }

/**
 * @brief Device init of every port: calls the driver's init, then applies the line settings, the
 * early console's if the port was one.
 *
 * @param dev Port device.
 * @return 0 or a negative errno.
 */
int pbl_uart_dev_init(const struct pbl_device *dev);

/**
 * @brief Hand a received byte to the receive callback.
 *
 * Called by the port driver from its interrupt.
 *
 * @param uart Port.
 * @param c Byte.
 * @return true if reception is still enabled, false if the driver must hold further bytes back.
 */
bool pbl_uart_receive(const struct pbl_uart *uart, uint8_t c);

/**
 * @brief Report that the peer of a suspended port asked to send, from the driver's interrupt.
 *
 * The driver disarms its wake-up first.
 *
 * @param uart Port.
 */
void pbl_uart_wake(const struct pbl_uart *uart);

/**
 * @brief Get the bytes to send next.
 *
 * Called by the port driver from its interrupt, or from tx_start(). The bytes stay in the buffer
 * until pbl_uart_tx_done().
 *
 * @param uart Port.
 * @param[out] data Bytes, contiguous in the buffer.
 * @return Number of bytes at @p data, 0 if the buffer is empty.
 */
size_t pbl_uart_tx_claim(const struct pbl_uart *uart, const uint8_t **data);

/**
 * @brief Report claimed bytes taken by the port.
 *
 * @param uart Port.
 * @param n Number of bytes, from the start of the last claim.
 */
void pbl_uart_tx_done(const struct pbl_uart *uart, size_t n);

/**
 * @brief Report that the port took all that was queued.
 *
 * Called by the port driver from its interrupt, or from tx_start(), once the buffer is empty.
 * The driver's flush() waits for what the port still holds.
 *
 * @param uart Port.
 */
void pbl_uart_tx_idle(const struct pbl_uart *uart);

/**
 * @brief tx_start() of a port that takes bytes without making the writer wait: sends all that
 * is queued with the driver's poll_out().
 *
 * @param uart Port.
 */
void pbl_uart_tx_start_polled(const struct pbl_uart *uart);

/** @} */
