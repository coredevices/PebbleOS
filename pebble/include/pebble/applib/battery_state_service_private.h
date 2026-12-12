/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/battery_state_service.h>
#include <pebble/applib/event_service_client.h>

typedef struct BatteryStateServiceState {
  BatteryStateHandler handler;

  EventServiceInfo bss_info;
} BatteryStateServiceState;

void battery_state_service_state_init(BatteryStateServiceState *state);
