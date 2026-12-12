/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/work.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/services/idle_watchdog.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(bool, bt_link_is_connected);
FAKE_VALUE_FUNC(BatteryChargeState, battery_get_charge_state);
FAKE_VALUE_FUNC(int, pbl_power_cut);
FAKE_VOID_FUNC(pbl_wallclock_work_init, struct pbl_wallclock_work *, pbl_work_fn_t);
FAKE_VOID_FUNC(pbl_wallclock_work_start, struct pbl_workq *, struct pbl_wallclock_work *, uint32_t,
               uint32_t);
FAKE_VALUE_FUNC(bool, pbl_wallclock_work_stop, struct pbl_wallclock_work *);

static EventServiceInfo *s_subscriptions[PEBBLE_NUM_EVENTS];

void event_service_client_subscribe(EventServiceInfo *service_info) {
  s_subscriptions[service_info->type] = service_info;
}

struct pbl_wire_channel bt_connection_chan;

#define MAX_WIRE_SUBSCRIBERS 4
static struct pbl_wire_subscriber *s_wire_subscribers[MAX_WIRE_SUBSCRIBERS];
static size_t s_num_wire_subscribers;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert_lt(s_num_wire_subscribers, MAX_WIRE_SUBSCRIBERS);
  s_wire_subscribers[s_num_wire_subscribers++] = subscriber;
}

bool pbl_sys_work_call(pbl_work_call_fn_t fn, void *data) {
  fn(data);
  return true;
}

static void prv_feed(PebbleEventType type) {
  EventServiceInfo *info = s_subscriptions[type];
  pbl_test_assert(info && info->handler);
  PebbleEvent e = {.type = type};
  info->handler(&e, info->context);
}

static void prv_publish(struct pbl_wire_channel *chan) {
  bool subscribed = false;
  for (size_t i = 0; i < s_num_wire_subscribers; i++) {
    if (s_wire_subscribers[i]->chan == chan) {
      s_wire_subscribers[i]->fn(nullptr, s_wire_subscribers[i]->context);
      subscribed = true;
    }
  }
  pbl_test_assert(subscribed);
}

static void prv_timeout(void) {
  pbl_test_assert_eq(pbl_wallclock_work_init_fake.call_count, 1);
  struct pbl_wallclock_work *w = pbl_wallclock_work_init_fake.arg0_val;
  pbl_wallclock_work_init_fake.arg1_val(&w->work);
}

PBL_TEST_SETUP(idle_watchdog) {
  RESET_FAKE(bt_link_is_connected);
  RESET_FAKE(battery_get_charge_state);
  RESET_FAKE(pbl_power_cut);
  RESET_FAKE(pbl_wallclock_work_init);
  RESET_FAKE(pbl_wallclock_work_start);
  RESET_FAKE(pbl_wallclock_work_stop);
  FFF_RESET_HISTORY();
  memset(s_subscriptions, 0, sizeof(s_subscriptions));
  s_num_wire_subscribers = 0;
  prf_idle_watchdog_init();
}

PBL_TEST_TEARDOWN(idle_watchdog) {
  prf_idle_watchdog_stop();
}

PBL_TEST(idle_watchdog, start_arms_ten_minutes) {
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.call_count, 0);
  prf_idle_watchdog_start();
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_wallclock_work_start_fake.arg0_val, &pbl_sys_workq_high);
  pbl_test_assert_ptr_eq(pbl_wallclock_work_start_fake.arg1_val,
                         pbl_wallclock_work_init_fake.arg0_val);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.arg2_val, 60);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.arg3_val, 10);
}

PBL_TEST(idle_watchdog, activity_feeds_while_running) {
  // Not running: activity is ignored.
  prv_feed(PEBBLE_BUTTON_DOWN_EVENT);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.call_count, 0);

  prf_idle_watchdog_start();
  prv_feed(PEBBLE_BUTTON_DOWN_EVENT);
  prv_publish(&bt_connection_chan);
  prv_publish(&battery_connection_chan);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.call_count, 4);

  prf_idle_watchdog_stop();
  pbl_test_assert_eq(pbl_wallclock_work_stop_fake.call_count, 1);
  prv_feed(PEBBLE_BUTTON_DOWN_EVENT);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.call_count, 4);
}

PBL_TEST(idle_watchdog, timeout_cuts_power) {
  prv_timeout();
  pbl_test_assert_eq(pbl_power_cut_fake.call_count, 1);
}

PBL_TEST(idle_watchdog, timeout_kept_alive) {
  bt_link_is_connected_fake.return_val = true;
  prv_timeout();
  pbl_test_assert_eq(pbl_power_cut_fake.call_count, 0);

  bt_link_is_connected_fake.return_val = false;
  battery_get_charge_state_fake.return_val = (BatteryChargeState){.is_plugged = true};
  prv_timeout();
  pbl_test_assert_eq(pbl_power_cut_fake.call_count, 0);
}
