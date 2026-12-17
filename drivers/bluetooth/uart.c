/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/device.h>
#include <pbl/drivers/bt_hci/uart.h>
#include <pbl/drivers/uart.h>
#include <pbl/util/misc.h>

static const struct pbl_bt_hci_uart *prv_get(const struct pbl_bt_hci *hci) {
  return PBL_CONTAINER_OF(hci, const struct pbl_bt_hci_uart, hci);
}

static void prv_rx(const struct pbl_uart *uart, uint8_t byte, void *arg) {
  const struct pbl_bt_hci_uart *h4 = arg;
  struct pbl_bt_hci_uart_state *state = h4->state;

  // The byte has left the UART: it is kept, and the rest waits in the UART
  if (pbl_bt_hci_rx(&h4->hci, &byte, 1U) == 0U) {
    state->held = byte;
    state->stalled = true;
    (void)pbl_uart_rx_disable(uart);
  }
}

static int prv_open(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_uart *h4 = prv_get(hci);

  h4->state->stalled = false;

  return pbl_uart_rx_enable(*h4->uart, prv_rx, (void *)h4);
}

static int prv_close(const struct pbl_bt_hci *hci) {
  return pbl_uart_rx_disable(*prv_get(hci)->uart);
}

static void prv_rx_resume(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_uart *h4 = prv_get(hci);
  struct pbl_bt_hci_uart_state *state = h4->state;

  if (!state->stalled || pbl_bt_hci_rx(hci, &state->held, 1U) == 0U) {
    return;
  }

  state->stalled = false;
  (void)pbl_uart_rx_enable(*h4->uart, prv_rx, (void *)h4);
}

static int prv_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len) {
  const struct pbl_bt_hci_uart *h4 = prv_get(hci);
  const uint8_t *bytes = data;

  for (size_t i = 0U; i < len; i++) {
    pbl_uart_poll_out(*h4->uart, bytes[i]);
  }

  return 0;
}

static int prv_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len) {
  return prv_tx_write(hci, &type, 1U);
}

const struct pbl_bt_hci_ops pbl_bt_hci_uart_ops = {
  .open = prv_open,
  .close = prv_close,
  .tx_begin = prv_tx_begin,
  .tx_write = prv_tx_write,
  .rx_resume = prv_rx_resume,
};

int pbl_bt_hci_uart_init(const struct pbl_device *dev) {
  const struct pbl_bt_hci_uart *h4 = PBL_CONTAINER_OF(dev, const struct pbl_bt_hci_uart, hci.dev);

  return pbl_device_init(&(*h4->uart)->dev);
}

PBL_BT_HCI_UART_DEFINE(pbl_bt_hci_uart, "bt_hci", &BT_HCI_UART);
