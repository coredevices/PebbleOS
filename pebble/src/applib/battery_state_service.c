/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>

#include <pebble/applib/battery_state_service.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/battery/battery_state.h>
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

static void do_handle(void *data, void *context) {
  BatteryStateServiceState *state = prv_get_state(PebbleTask_Unknown);
  PBL_ASSERTN(state->handler != nullptr);
  state->handler(sys_battery_get_charge_state());
}

void battery_state_service_subscribe(BatteryStateHandler handler) {
  BatteryStateServiceState *state = prv_get_state(PebbleTask_Unknown);
  state->handler = handler;
  observer_add(&state->observer);
}

BatteryChargeState battery_state_service_peek(void) {
  return (sys_battery_get_charge_state());
}

void battery_state_service_unsubscribe(void) {
  BatteryStateServiceState *state = prv_get_state(PebbleTask_Unknown);
  observer_remove(&state->observer);
  state->handler = nullptr;
}

void battery_state_service_state_init(BatteryStateServiceState *state) {
  *state = (BatteryStateServiceState){
    .observer = {
      .observers = &battery_state_observers,
      .fn = do_handle,
    },
  };
}
