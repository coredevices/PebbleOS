/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/uart.h>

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
  bool early;
};
/** @endcond */

/**
 * @brief Port driver operations.
 *
 * Called with interrupts locked, except init(), tx_ready() and tx_idle(), which only read the port
 * so that the class waits on them with interrupts enabled.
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
  /** Optional. Whether the port has room for a byte. */
  bool (*tx_ready)(const struct pbl_uart *uart);
  /** Send a byte, waiting for room. */
  void (*poll_out)(const struct pbl_uart *uart, uint8_t c);
  /** Optional. Whether the bytes sent have left the port. */
  bool (*tx_idle)(const struct pbl_uart *uart);
  /** Optional. Wait until the bytes sent have left the port, once tx_idle() holds. */
  void (*flush)(const struct pbl_uart *uart);
  /**
   * Start reception, handing bytes to pbl_uart_receive(). Returns 0 or a negative errno. May be
   * called from the port's interrupt.
   */
  int (*rx_enable)(const struct pbl_uart *uart);
  /** Stop reception. May be called from the port's interrupt. */
  void (*rx_disable)(const struct pbl_uart *uart);
};

/** @brief A serial port. */
struct pbl_uart {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_uart_ops *ops;
  /** Runtime state. */
  struct pbl_uart_state *state;
  /** Initial baud rate, in bits per second. */
  uint32_t baudrate;
};

/**
 * @brief Define the class state of port @p sym, for the @c PBL_UART_*_DEFINE() macro of a driver.
 *
 * @param sym Symbol of the port instance.
 */
#define PBL_UART_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);    \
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

/** @} */
