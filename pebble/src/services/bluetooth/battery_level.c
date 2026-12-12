/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/bluetooth/bas.h>

#include <pebble/applib/event_service_client.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/bluetooth/battery_level.h>
#include <pebble/syscall/syscall.h>

static void prv_battery_state_changed(void *data, void *context);

static struct observer s_battery_observer = {
  .observers = &battery_state_observers,
  .fn = prv_battery_state_changed,
};

static void prv_execute_on_main(CallbackEventCallback cb) {
  if (pebble_task_get_current() != PebbleTask_Main) {
    main_work_call(cb, nullptr);
  } else {
    cb(nullptr);
  }
}

static void prv_battery_state_changed(void *data, void *context) {
  pbl_bt_bas_handle_update(battery_get_precise_charge_state().pct);
}

static void prv_start_main(void *unused) {
  BatteryChargeState battery_state;

  battery_state = sys_battery_get_charge_state();
  pbl_bt_bas_handle_update(battery_state.charge_percent);

  observer_add(&s_battery_observer);
}

static void prv_stop_main(void *unused) {
  observer_remove(&s_battery_observer);
}

void bt_battery_level_start(void) {
  prv_execute_on_main(prv_start_main);
}

void bt_battery_level_stop(void) {
  prv_execute_on_main(prv_stop_main);
}
