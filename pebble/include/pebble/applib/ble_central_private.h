/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/applib/ble_central.h>

//! What a process holds while it uses the API, on its heap.
typedef struct BLECentralSession {
  struct pbl_wire_subscriber subscriber;
  BLECentralHandlers handlers;
  void *context;
  //! Events dropped as the process was too slow to take them.
  uint32_t dropped;
  //! Where events are taken to.
  uint8_t buf[];
} BLECentralSession;

//! Kept small: it lives in the process's runtime RAM, which is tight.
typedef struct BLECentralState {
  BLECentralSession *session;
  //! Bumped on release, so that a drain that a handler released stops.
  uint32_t generation;
} BLECentralState;

void ble_central_state_init(BLECentralState *state);
