/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/dark_mode_service.h>
#include <pebble/observers/observers.h>

typedef struct DarkModeServiceState {
  DarkModeHandler handler;
  struct observer observer;
} DarkModeServiceState;

void dark_mode_service_state_init(DarkModeServiceState *state);
