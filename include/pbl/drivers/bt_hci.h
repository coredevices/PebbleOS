/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_bt_hci Bluetooth HCI
 * @ingroup drivers
 * @brief Bluetooth controllers a host talks HCI to.
 *
 * A controller carries H4 packets: a packet type byte, then the packet. Opening it powers it up
 * and sets it up, which can take a while, and then hands what it receives to a callback. What the
 * callback does not take waits in the driver, or in the controller, until pbl_bt_hci_rx_resume().
 * A packet is sent between pbl_bt_hci_tx_begin() and pbl_bt_hci_tx_end(), so the driver can wake
 * the controller first and keep packets whole.
 *
 * @code{.c}
 * ret = pbl_bt_hci_open(BT_HCI, prv_rx, nullptr);
 * ...
 * ret = pbl_bt_hci_tx_begin(BT_HCI, PBL_BT_HCI_H4_CMD, cmd_len);
 * if (ret == 0) {
 *   ret = pbl_bt_hci_tx_write(BT_HCI, cmd, cmd_len);
 *   ret2 = pbl_bt_hci_tx_end(BT_HCI);
 * }
 * @endcode
 * @{
 */

/** @brief H4 packet type of commands. */
#define PBL_BT_HCI_H4_CMD 0x01U
/** @brief H4 packet type of asynchronous data. */
#define PBL_BT_HCI_H4_ACL 0x02U
/** @brief H4 packet type of synchronous data. */
#define PBL_BT_HCI_H4_SCO 0x03U
/** @brief H4 packet type of events. */
#define PBL_BT_HCI_H4_EVT 0x04U
/** @brief H4 packet type of isochronous data. */
#define PBL_BT_HCI_H4_ISO 0x05U

struct pbl_bt_hci;

/** @brief The board's Bluetooth controller. */
extern const struct pbl_bt_hci *const BT_HCI;

/**
 * @brief Receive callback, with the H4 stream: packet types and packets.
 *
 * Called from an interrupt or a thread, one call at a time.
 *
 * @param hci Controller.
 * @param data Bytes received.
 * @param len Number of bytes.
 * @param arg Argument given to pbl_bt_hci_open().
 * @return Number of bytes taken. If fewer than @p len, no more is handed over until
 *         pbl_bt_hci_rx_resume(), from the first byte not taken.
 */
typedef size_t (*pbl_bt_hci_rx_cb_t)(const struct pbl_bt_hci *hci, const uint8_t *data, size_t len,
                                     void *arg);

/**
 * @brief Power a controller up and set it up, then hand what it receives to @p cb.
 *
 * May take seconds, as for a controller loaded with a patch first.
 *
 * @param hci Controller.
 * @param cb Receive callback.
 * @param arg Callback argument.
 * @retval 0 Success.
 * @retval -EALREADY Already open.
 * @retval -ENODEV The controller is not ready.
 * @return Another negative errno if the controller did not come up.
 */
int pbl_bt_hci_open(const struct pbl_bt_hci *hci, pbl_bt_hci_rx_cb_t cb, void *arg);

/**
 * @brief Stop receiving and power a controller down.
 *
 * @param hci Controller.
 * @return 0 or a negative errno.
 */
int pbl_bt_hci_close(const struct pbl_bt_hci *hci);

/**
 * @brief Hand over again what the receive callback did not take.
 *
 * Called from a thread once the callback has room again.
 *
 * @param hci Open controller.
 */
void pbl_bt_hci_rx_resume(const struct pbl_bt_hci *hci);

/**
 * @brief Start sending a packet, waking the controller if it sleeps.
 *
 * On success, the packet is written with pbl_bt_hci_tx_write() and ended with pbl_bt_hci_tx_end().
 * Other threads wait until then.
 *
 * @param hci Open controller.
 * @param type H4 packet type, @c PBL_BT_HCI_H4_*.
 * @param len Length of the packet, past its type.
 * @retval 0 Success.
 * @retval -ETIMEDOUT The controller did not wake, or had no room for the packet.
 * @retval -EMSGSIZE The packet is longer than the controller takes.
 * @return Another negative errno otherwise.
 */
int pbl_bt_hci_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len);

/**
 * @brief Send part of the packet started with pbl_bt_hci_tx_begin().
 *
 * @param hci Controller.
 * @param data Bytes.
 * @param len Number of bytes.
 * @return 0 or a negative errno.
 */
int pbl_bt_hci_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len);

/**
 * @brief End the packet started with pbl_bt_hci_tx_begin().
 *
 * @param hci Controller.
 * @return 0, or a negative errno if the packet was not sent.
 */
int pbl_bt_hci_tx_end(const struct pbl_bt_hci *hci);

/** @} */
