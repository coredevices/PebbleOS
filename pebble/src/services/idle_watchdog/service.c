/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdatomic.h>

#include <pbl/kernel/reboot.h>
#include <pbl/kernel/work.h>

#include <pebble/core/input_buttons.h>
#include <pebble/observers/observers.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/services/idle_watchdog.h>

#define PRF_IDLE_TIMEOUT_MINUTES 10
static struct pbl_wallclock_work s_is_idle_timer;
static atomic_bool s_running;

static void prv_handle_watchdog_timeout_cb(void *not_used) {
  if (bt_link_is_connected()) {
    // We are still connected, don't shut down
    return;
  }

  BatteryChargeState current_state = battery_get_charge_state();
  if (current_state.is_plugged) {
    // We are plugged in, don't shut down
    return;
  }

  (void)pbl_power_cut();
}

static void prv_handle_watchdog_timeout(struct pbl_work *work) {
  pbl_sys_work_call(prv_handle_watchdog_timeout_cb, nullptr);
}

static void prv_feed(void) {
  if (atomic_load_explicit(&s_running, memory_order_relaxed)) {
    pbl_wallclock_work_start(&pbl_sys_workq_high, &s_is_idle_timer, 60, PRF_IDLE_TIMEOUT_MINUTES);
  }
}

static void prv_observer_feed(void *data, void *context) {
  prv_feed();
}

static struct observer s_bt_observer = {
  .observers = &bt_connection_observers,
  .fn = prv_observer_feed,
};

static struct observer s_battery_observer = {
  .observers = &battery_connection_observers,
  .fn = prv_observer_feed,
};

static void prv_button_feed(void *data, void *context) {
  if (button_event_unpack(data).down) {
    prv_feed();
  }
}

static struct observer s_button_observer = {
  .observers = &button_observers,
  .fn = prv_button_feed,
};

void prf_idle_watchdog_init(void) {
  pbl_wallclock_work_init(&s_is_idle_timer, prv_handle_watchdog_timeout);

  observer_add(&s_bt_observer);

  observer_add(&s_battery_observer);

  observer_add(&s_button_observer);
}

void prf_idle_watchdog_start(void) {
  pbl_wallclock_work_start(&pbl_sys_workq_high, &s_is_idle_timer, 60, PRF_IDLE_TIMEOUT_MINUTES);
  atomic_store_explicit(&s_running, true, memory_order_relaxed);
}

void prf_idle_watchdog_stop(void) {
  atomic_store_explicit(&s_running, false, memory_order_relaxed);
  pbl_wallclock_work_stop(&s_is_idle_timer);
}
