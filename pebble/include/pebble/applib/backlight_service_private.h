/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/backlight_service.h>
#include <pebble/core/pebble_tasks.h>

typedef struct BacklightServiceState {
  BacklightHandler handler;
  struct pbl_wire_subscriber subscriber;
} BacklightServiceState;

void backlight_service_state_init(BacklightServiceState *state);
