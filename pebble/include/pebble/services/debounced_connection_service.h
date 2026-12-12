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
 * @ref debounced_connection_observers, but a disconnection is only reported, with the
 * disconnection vibe, if the connection is not restored within 25 seconds. This makes the
 * connection appear more reliable.
 * @{
 */

/**
 * @brief Notified when a debounced connection changes.
 *
 * The data is a @ref PebbleCommSessionEvent, packed with comm_session_event_pack().
 */
OBSERVERS_DECLARE(debounced_connection_observers);

/** @brief Initialize the service from the current connection state. */
void debounced_connection_service_init(void);

/**
 * @brief Handle a comm session open or close event.
 *
 * @param e Comm session event.
 */
void debounced_connection_service_handle_event(PebbleCommSessionEvent *e);

/** @} */
