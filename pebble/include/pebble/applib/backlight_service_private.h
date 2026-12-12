/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/backlight_service.h>
#include <pebble/applib/event_service_client.h>

typedef struct BacklightServiceState {
  BacklightHandler handler;
  EventServiceInfo bls_info;
} BacklightServiceState;

void backlight_service_state_init(BacklightServiceState *state);
