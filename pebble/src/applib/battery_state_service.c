/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>

#include <pebble/applib/battery_state_service.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/event_service.h>
#include <pebble/syscall/syscall.h>

// ----------------------------------------------------------------------------------------------------
static BatteryStateServiceState *prv_get_state(PebbleTask task) {
  if (task == PebbleTask_Unknown) {
    task = pebble_task_get_current();
  }

  if (task == PebbleTask_App) {
    return app_state_get_battery_state_service_state();
  } else if (task == PebbleTask_Worker) {
    return worker_state_get_battery_state_service_state();
  } else {
    pbl_panic();
  }
}

static void do_handle(PebbleEvent *e, void *context) {
  BatteryStateServiceState *state = prv_get_state(PebbleTask_Unknown);
  PBL_ASSERTN(state->handler != nullptr);
  state->handler(sys_battery_get_charge_state());
}

void battery_state_service_init(void) {
  event_service_init(PEBBLE_BATTERY_STATE_CHANGE_EVENT, nullptr, nullptr);
}

void battery_state_service_subscribe(BatteryStateHandler handler) {
  BatteryStateServiceState *state = prv_get_state(PebbleTask_Unknown);
  state->handler = handler;
  event_service_client_subscribe(&state->bss_info);
}

BatteryChargeState battery_state_service_peek(void) {
  return (sys_battery_get_charge_state());
}

void battery_state_service_unsubscribe(void) {
  BatteryStateServiceState *state = prv_get_state(PebbleTask_Unknown);
  event_service_client_unsubscribe(&state->bss_info);
  state->handler = nullptr;
}

void battery_state_service_state_init(BatteryStateServiceState *state) {
  *state = (BatteryStateServiceState){
    .bss_info = {
      .type = PEBBLE_BATTERY_STATE_CHANGE_EVENT,
      .handler = &do_handle,
    },
  };
}
