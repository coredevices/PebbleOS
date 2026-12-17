/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/battery_state_service.h>
#include <pebble/core/pebble_tasks.h>

typedef struct BatteryStateServiceState {
  BatteryStateHandler handler;

  struct pbl_wire_subscriber subscriber;
} BatteryStateServiceState;

void battery_state_service_state_init(BatteryStateServiceState *state);
