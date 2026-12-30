/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/pp/protocol.h>
#include <pbl/pp/session.h>
#include <pbl/util/uuid.h>
#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_app_session App sessions
 * @ingroup services
 * @brief Pebble protocol session serving the running watch app.
 * @{
 */

/**
 * @brief Get the session serving the running watch app.
 *
 * For apps that use PebbleKit JS this is the system session.
 *
 * @return The session, or NULL if none can serve the app.
 */
struct pbl_pp_session *app_session_get_current(void);

/**
 * @brief Restrict a session to the one the running app may use.
 *
 * NULL selects the app's session; any other session is kept only if it is the app's session.
 *
 * @param[in,out] session Session to check; set to NULL if not permitted or none is open.
 */
void app_session_sanitize(struct pbl_pp_session **session);

/**
 * @brief Check whether the running app may send to an endpoint.
 *
 * @param endpoint_id Pebble protocol endpoint.
 * @return true if the endpoint is open to apps.
 */
bool app_session_is_endpoint_allowed(uint16_t endpoint_id);

/**
 * @brief Send data for the running app, waiting until it is queued.
 *
 * Prioritizes the app in the install cache and makes the link responsive for a while.
 *
 * @param session Session to send on, NULL for the app's session; see app_session_sanitize().
 * @param endpoint_id Pebble protocol endpoint.
 * @param data Data to send.
 * @param length Length of @p data in bytes.
 * @return 0 on success, -ENOTCONN if no session can serve the app, or the error of the send.
 */
int app_session_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                     size_t length);

/**
 * @brief Check whether the running app's phone counterpart announced a capability.
 *
 * Answers from a per-app cache while no session is open.
 *
 * @param capability Capability.
 * @return true if the capability was announced.
 */
bool app_session_has_capability(enum pbl_pp_capability capability);

/**
 * @brief Forget the cached capabilities of an app.
 *
 * @param app_uuid UUID of the app.
 */
void app_session_capabilities_evict(const Uuid *app_uuid);

/**
 * @brief Get the capabilities of the phone app, as its last system session gave them.
 *
 * They are kept across disconnections and reboots, and
 * they are published on @ref app_session_system_capabilities_chan when they change. Prefer
 * pbl_pp_session_get_capabilities() when connected.
 *
 * @param[out] capabilities_out Capabilities, zero if none are known.
 */
void app_session_get_system_capabilities(struct pbl_pp_capabilities *capabilities_out);

/**
 * @brief Published, with no data, when the capabilities of the phone app change.
 *
 * Subscribers read them with app_session_get_system_capabilities().
 */
PBL_WIRE_CHANNEL_DECLARE(app_session_system_capabilities_chan);

/** @brief Compact the capability cache. Called once at boot. */
void app_session_capabilities_init(void);

/** @} */
