/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/core/comm_session.h>

/**
 * @defgroup services_debounced_connection_service Debounced connection service
 * @ingroup services
 * @brief Hides short phone disconnections from apps.
 *
 * Tracks the connection to the mobile app (system session) and to the third-party apps using
 * PebbleKit that it relays (hybrid session). Connections are reported right away to
 * @ref debounced_connection_chan, but a disconnection is only reported, with the
 * disconnection vibe, if the connection is not restored within 25 seconds. This makes the
 * connection appear more reliable.
 * @{
 */

/**
 * @brief Published when a debounced connection changes.
 *
 * The data is a @ref PebbleCommSessionEvent, packed with comm_session_event_pack().
 */
PBL_WIRE_CHANNEL_DECLARE(debounced_connection_chan);

/** @brief Initialize the service from the current connection state. */
void debounced_connection_service_init(void);

/**
 * @brief Handle a comm session open or close event.
 *
 * @param e Comm session event.
 */
void debounced_connection_service_handle_event(PebbleCommSessionEvent *e);

/**
 * @brief Check whether the mobile app is connected, debounced.
 *
 * @return True if connected or disconnected for less than the debounce time.
 */
bool debounced_connection_service_mobile_app_is_connected(void);

/**
 * @brief Check whether a third-party app using PebbleKit is connected, debounced.
 *
 * @return True if connected or disconnected for less than the debounce time.
 */
bool debounced_connection_service_pebblekit_is_connected(void);

/** @} */
