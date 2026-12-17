/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/bt_hci.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_bt_hci_driver Bluetooth HCI driver interface
 * @ingroup drivers_bt_hci
 * @brief What a Bluetooth HCI driver implements.
 *
 * A driver embeds a struct pbl_bt_hci, initialized with PBL_BT_HCI_INIT(), and implements the
 * struct pbl_bt_hci_ops the class calls. It hands received bytes to pbl_bt_hci_rx() once open, and
 * holds back what is not taken until its @c rx_resume operation, where it can.
 * @{
 */

/** @brief Bluetooth HCI driver operations. */
struct pbl_bt_hci_ops {
  /** Power the controller up and set it up. Called with the device lock held. */
  int (*open)(const struct pbl_bt_hci *hci);
  /** Power the controller down. Called with the device lock held. */
  int (*close)(const struct pbl_bt_hci *hci);
  /** Start a packet of @p len bytes, waking the controller. Called with the transmit lock held. */
  int (*tx_begin)(const struct pbl_bt_hci *hci, uint8_t type, size_t len);
  /** Send part of a packet. */
  int (*tx_write)(const struct pbl_bt_hci *hci, const void *data, size_t len);
  /** Optional. End a packet. */
  int (*tx_end)(const struct pbl_bt_hci *hci);
  /** Optional. Hand over again what pbl_bt_hci_rx() did not take. Called from a thread. */
  void (*rx_resume)(const struct pbl_bt_hci *hci);
};

/** @brief Bluetooth HCI runtime state. */
struct pbl_bt_hci_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Transmit lock, held from pbl_bt_hci_tx_begin() to pbl_bt_hci_tx_end(). */
  struct pbl_mutex tx_lock;
  /** Receive callback. */
  pbl_bt_hci_rx_cb_t rx_cb;
  /** Receive callback argument. */
  void *rx_arg;
  /** Open. */
  bool open;
};

/** @brief Bluetooth controller. */
struct pbl_bt_hci {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_bt_hci_ops *ops;
  /** Runtime state. */
  struct pbl_bt_hci_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_bt_hci_class;
/** @endcond */

/**
 * @brief Hand received bytes to the receive callback. For drivers, from any context, one call at a
 * time.
 *
 * @param hci Controller.
 * @param data Bytes of the H4 stream.
 * @param len Number of bytes.
 * @return Number of bytes taken. If fewer than @p len, the rest is handed over from the
 *         @c rx_resume operation.
 */
static inline size_t pbl_bt_hci_rx(const struct pbl_bt_hci *hci, const uint8_t *data, size_t len) {
  return hci->state->rx_cb(hci, data, len, hci->state->rx_arg);
}

/**
 * @brief Define the runtime state of a Bluetooth controller.
 *
 * @param sym Symbol of the controller.
 */
#define PBL_BT_HCI_STATE_DEFINE(sym)                    \
  PBL_DEVICE_STATE_DEFINE(sym);                         \
  static struct pbl_bt_hci_state sym##_bt_hci_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                      \
    .tx_lock = PBL_MUTEX_INITIALIZER,                   \
  }

/**
 * @brief Initialize the struct pbl_bt_hci of a driver.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _init Device init, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_BT_HCI_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_bt_hci_class), \
    .ops = (_ops),                                                               \
    .state = &sym##_bt_hci_state,                                                \
  }

/** @} */
