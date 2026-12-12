/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/connection_service.h>
#include <pebble/observers/observers.h>

typedef struct ConnectionServiceState {
  ConnectionHandlers handlers;
  struct observer observer;
} ConnectionServiceState;

void connection_service_state_init(ConnectionServiceState *state);
