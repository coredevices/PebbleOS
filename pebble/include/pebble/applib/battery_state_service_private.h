/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/battery_state_service.h>
#include <pebble/observers/observers.h>

typedef struct BatteryStateServiceState {
  BatteryStateHandler handler;

  struct observer observer;
} BatteryStateServiceState;

void battery_state_service_state_init(BatteryStateServiceState *state);
