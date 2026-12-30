/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup core_comm_session Comm sessions
 * @brief Opening and closing of the Pebble Protocol sessions with the phone.
 * @{
 */

/** @brief A comm session opened or closed. */
typedef struct PebbleCommSessionEvent {
  /** Whether the session opened. */
  bool is_open;
  /** Whether it is the session of the mobile app, not of a third-party app using it. */
  bool is_system;
} PebbleCommSessionEvent;

/**
 * @brief Published when a comm session opens or closes.
 *
 * The data is the event, packed with comm_session_event_pack().
 */
PBL_WIRE_CHANNEL_DECLARE(comm_session_chan);

/**
 * @brief Published when the mobile app tells which operating system it runs on.
 *
 * The data is the @c enum pbl_pp_remote_os cast to a pointer.
 */
PBL_WIRE_CHANNEL_DECLARE(remote_app_info_chan);

/**
 * @brief Pack a comm session event as the data of a notification.
 *
 * @param event Event.
 * @return Data.
 */
static inline void *comm_session_event_pack(PebbleCommSessionEvent event) {
  return (void *)(uintptr_t)((event.is_open ? 1U : 0U) | (event.is_system ? 2U : 0U));
}

/**
 * @brief Unpack a comm session event from the data of a notification.
 *
 * @param data Data.
 * @return Event.
 */
static inline PebbleCommSessionEvent comm_session_event_unpack(void *data) {
  const uintptr_t bits = (uintptr_t)data;

  return (PebbleCommSessionEvent){
    .is_open = (bits & 1U) != 0U,
    .is_system = (bits & 2U) != 0U,
  };
}

/** @} */
