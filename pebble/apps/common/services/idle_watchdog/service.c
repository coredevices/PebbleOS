/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdatomic.h>

#include <pbl/kernel/reboot.h>
#include <pbl/kernel/work.h>
#include <pbl/wire/wire.h>

#include <pebble/core/input_buttons.h>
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

static void prv_subscriber_feed(void *data, void *context) {
  prv_feed();
}

static struct pbl_wire_subscriber s_bt_subscriber = {
  .chan = &bt_connection_chan,
  .fn = prv_subscriber_feed,
};

static struct pbl_wire_subscriber s_battery_subscriber = {
  .chan = &battery_connection_chan,
  .fn = prv_subscriber_feed,
};

static void prv_button_feed(void *data, void *context) {
  if (button_event_unpack(data).down) {
    prv_feed();
  }
}

static struct pbl_wire_subscriber s_button_subscriber = {
  .chan = &button_chan,
  .fn = prv_button_feed,
};

void prf_idle_watchdog_init(void) {
  pbl_wallclock_work_init(&s_is_idle_timer, prv_handle_watchdog_timeout);

  pbl_wire_subscribe(&s_bt_subscriber);

  pbl_wire_subscribe(&s_battery_subscriber);

  pbl_wire_subscribe(&s_button_subscriber);
}

void prf_idle_watchdog_start(void) {
  pbl_wallclock_work_start(&pbl_sys_workq_high, &s_is_idle_timer, 60, PRF_IDLE_TIMEOUT_MINUTES);
  atomic_store_explicit(&s_running, true, memory_order_relaxed);
}

void prf_idle_watchdog_stop(void) {
  atomic_store_explicit(&s_running, false, memory_order_relaxed);
  pbl_wallclock_work_stop(&s_is_idle_timer);
}
