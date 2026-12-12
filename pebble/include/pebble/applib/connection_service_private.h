/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/connection_service.h>
#include <pebble/core/pebble_tasks.h>

typedef struct ConnectionServiceState {
  ConnectionHandlers handlers;
  struct pbl_wire_subscriber subscriber;
} ConnectionServiceState;

void connection_service_state_init(ConnectionServiceState *state);
