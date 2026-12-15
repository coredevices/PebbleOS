/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/bt_hci/driver.h>
#include <pbl/drivers/uart/driver.h>

/**
 * @defgroup drivers_bt_hci_uart H4 over UART
 * @ingroup drivers_bt_hci
 * @brief Controllers that need no setup, carrying H4 packets over a UART.
 *
 * Reception pauses while the host has no room, so the UART holds the rest back.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_bt_hci_uart_state {
  uint8_t held;
  volatile bool stalled;
};
/** @endcond */

/** @brief H4 over UART controller. */
struct pbl_bt_hci_uart {
  /** Controller. */
  struct pbl_bt_hci hci;
  /** Driver runtime state. */
  struct pbl_bt_hci_uart_state *state;
  /** UART, through the variable that points at it, such as a role. */
  const struct pbl_uart *const *uart;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_bt_hci_ops pbl_bt_hci_uart_ops;
int pbl_bt_hci_uart_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an H4 over UART controller.
 *
 * The UART is given through the variable that points at it, as a role is, and initialized with
 * the controller.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _uart Address of the UART's pointer.
 */
#define PBL_BT_HCI_UART_DEFINE(sym, _name, _uart)                                         \
  PBL_BT_HCI_STATE_DEFINE(sym);                                                           \
  static struct pbl_bt_hci_uart_state sym##_uart_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_bt_hci_uart, struct pbl_bt_hci, hci) = {            \
    .hci = PBL_BT_HCI_INIT(sym, _name, pbl_bt_hci_uart_init, NULL, &pbl_bt_hci_uart_ops), \
    .state = &sym##_uart_state,                                                           \
    .uart = (_uart),                                                                      \
  }

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_bt_hci pbl_bt_hci_uart;
/** @endcond */

/** @brief The controller on the board's @c BT_HCI_UART, with @c CONFIG_BT_HCI_UART. */
#define UART_BT_HCI (&pbl_bt_hci_uart)

/** @} */
