/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/bt_hci/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_bt_hci_class, "bt_hci");

int pbl_bt_hci_open(const struct pbl_bt_hci *hci, pbl_bt_hci_rx_cb_t cb, void *arg) {
  struct pbl_bt_hci_state *state = hci->state;
  int ret;

  if (!pbl_device_is_ready(&hci->dev)) {
    return -ENODEV;
  }

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  if (state->open) {
    ret = -EALREADY;
    goto out;
  }

  state->rx_cb = cb;
  state->rx_arg = arg;
  ret = hci->ops->open(hci);
  if (ret == 0) {
    state->open = true;
  }

out:
  pbl_mutex_unlock(&state->lock);

  return ret;
}

int pbl_bt_hci_close(const struct pbl_bt_hci *hci) {
  struct pbl_bt_hci_state *state = hci->state;
  int ret = 0;

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  if (state->open) {
    pbl_mutex_lock(&state->tx_lock, PBL_FOREVER);
    ret = hci->ops->close(hci);
    state->open = false;
    pbl_mutex_unlock(&state->tx_lock);
  }
  pbl_mutex_unlock(&state->lock);

  return ret;
}

void pbl_bt_hci_rx_resume(const struct pbl_bt_hci *hci) {
  if (hci->ops->rx_resume != nullptr) {
    hci->ops->rx_resume(hci);
  }
}

int pbl_bt_hci_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len) {
  struct pbl_bt_hci_state *state = hci->state;
  int ret;

  pbl_mutex_lock(&state->tx_lock, PBL_FOREVER);
  if (!state->open) {
    pbl_mutex_unlock(&state->tx_lock);
    return -ENODEV;
  }

  ret = hci->ops->tx_begin(hci, type, len);
  if (ret != 0) {
    pbl_mutex_unlock(&state->tx_lock);
  }

  return ret;
}

int pbl_bt_hci_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len) {
  return hci->ops->tx_write(hci, data, len);
}

int pbl_bt_hci_tx_end(const struct pbl_bt_hci *hci) {
  int ret = 0;

  if (hci->ops->tx_end != nullptr) {
    ret = hci->ops->tx_end(hci);
  }
  pbl_mutex_unlock(&hci->state->tx_lock);

  return ret;
}
