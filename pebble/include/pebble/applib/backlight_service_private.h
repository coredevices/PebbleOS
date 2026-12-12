/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/backlight_service.h>
#include <pebble/observers/observers.h>

typedef struct BacklightServiceState {
  BacklightHandler handler;
  struct observer observer;
} BacklightServiceState;

void backlight_service_state_init(BacklightServiceState *state);
