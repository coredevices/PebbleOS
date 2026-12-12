/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/bluetooth/responsiveness.h>
#include <pbl/wire/wire.h>

#include <nimble/ble.h>
#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_bluetooth_link Link
 * @ingroup services_bluetooth
 * @brief The connection of the watch: there is one at most, to a central.
 *
 * The link becomes the gateway's once it is encrypted and its peer is bonded: only then are the
 * services of the phone used. That, and the loss of it, is told to the gateway service; any
 * connection and disconnection publishes on @ref bt_connection_chan.
 * @{
 */

/**
 * @brief Published when a central connects or disconnects, with whether it is connected as data.
 *
 * The data is a @c bool cast to a pointer: `(bool)(uintptr_t)data`.
 */
PBL_WIRE_CHANNEL_DECLARE(bt_connection_chan);

/** @brief Published, with no data, when the kept device name of a bonded peer changes. */
PBL_WIRE_CHANNEL_DECLARE(bt_peer_name_chan);

/** @brief Start following the link. Call once the stack runs. */
void bt_link_init(void);

/** @brief Drop the link, reporting its gateway as lost. Call before the stack stops. */
void bt_link_deinit(void);

/**
 * @brief Get the connection handle of the link.
 *
 * @return The handle, @c BLE_HS_CONN_HANDLE_NONE if not connected.
 */
uint16_t bt_link_get_conn_handle(void);

/** @brief Tell whether a central is connected. */
bool bt_link_is_connected(void);

/**
 * @brief Tell whether a bonded peer is the one connected.
 *
 * @param identity Identity address of the peer.
 */
bool bt_link_is_connected_to(const ble_addr_t *identity);

/**
 * @brief Read the device name of the peer.
 *
 * The name of a bonded peer is kept with its bond, and @ref bt_peer_name_chan is
 * published on when it changes.
 */
void bt_link_read_peer_name(void);

/**
 * @brief Copy the device name of the peer, empty until it has been read.
 *
 * @param[out] name The name.
 * @param size Size of @p name.
 */
void bt_link_copy_peer_name(char *name, size_t size);

/** @brief Tell that a bond was added: the link may be the gateway's now. */
void bt_link_handle_bond_added(void);

/** @brief Tell that a bond was deleted: if it was the gateway's, the link is dropped. */
void bt_link_handle_bond_deleted(void);

/** @} */
