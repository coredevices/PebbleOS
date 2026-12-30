/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/dark_mode_service.h>
#include <pebble/core/pebble_tasks.h>

typedef struct DarkModeServiceState {
  DarkModeHandler handler;
  struct pbl_wire_subscriber subscriber;
} DarkModeServiceState;

void dark_mode_service_state_init(DarkModeServiceState *state);
