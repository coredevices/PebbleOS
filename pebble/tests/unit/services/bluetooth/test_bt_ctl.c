/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/init.h>

#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/advertising.h>
#include <pebble/services/bluetooth/battery_level.h>
#include <pebble/services/bluetooth/bluetooth_ctl.h>
#include <pebble/services/bluetooth/bonding.h>
#include <pebble/services/bluetooth/bt_settings.h>
#include <pebble/services/bluetooth/dis.h>
#include <pebble/services/bluetooth/gateway.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/services/bluetooth/local_id.h>
#include <pebble/services/bluetooth/pairability.h>

// What was started and stopped, in order.
static char s_log[512];

static void prv_log(const char *what) {
  if (s_log[0] != '\0') {
    strncat(s_log, " ", sizeof(s_log) - strlen(s_log) - 1);
  }
  strncat(s_log, what, sizeof(s_log) - strlen(s_log) - 1);
}

#define LOGGED(_fn) \
  void _fn(void) {  \
    prv_log(#_fn);  \
  }

LOGGED(bt_dis_init)
LOGGED(bt_handsfree_init)
LOGGED(bt_link_init)
LOGGED(bt_link_deinit)
LOGGED(bt_advertising_init)
LOGGED(bt_advertising_deinit)
LOGGED(bt_gateway_init)
LOGGED(bt_local_id_handle_start)
LOGGED(bt_battery_level_start)
LOGGED(bt_battery_level_stop)
LOGGED(bt_pairability_init)
LOGGED(bt_handsfree_handle_start)
LOGGED(bt_handsfree_handle_stop)

int pbl_bt_stop(void) {
  prv_log("pbl_bt_stop");
  return 0;
}

static const uint8_t s_ir[PBL_BT_PRF_STORE_KEY_SIZE] = {0x11, 0x22, 0x33};
static int s_root_keys_ret;
static int s_start_ret;

int bt_bonding_get_root_keys(uint8_t keys[][PBL_BT_PRF_STORE_KEY_SIZE]) {
  if (s_root_keys_ret != 0) {
    return s_root_keys_ret;
  }
  memset(keys, 0, PBL_BT_PRF_STORE_ROOT_KEY_NUM * PBL_BT_PRF_STORE_KEY_SIZE);
  memcpy(keys[PBL_BT_PRF_STORE_ROOT_KEY_IR], s_ir, sizeof(s_ir));
  return 0;
}

int pbl_bt_start(const uint8_t irk[16]) {
  // The identity is resolved with the root key.
  pbl_test_assert_mem_eq(irk, s_ir, sizeof(s_ir));
  prv_log("pbl_bt_start");
  return s_start_ret;
}

static bool s_saved_airplane;
static int s_saved_airplane_count;

bool bt_settings_get_airplane_mode(void) {
  return s_saved_airplane;
}

void bt_settings_set_airplane_mode(bool enable) {
  s_saved_airplane = enable;
  s_saved_airplane_count++;
}

// State changes, with the state subscribers read then
static int s_event_count;
static struct {
  bool airplane;
  bool running;
} s_last_state;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_test_assert_ptr_eq(chan, &bt_state_chan);
  s_last_state.airplane = bt_ctl_is_airplane_mode_on();
  s_last_state.running = bt_ctl_is_bluetooth_running();
  s_event_count++;
}

static bool s_expected_timer;

void sys_pbl_analytics_timer_start(enum pbl_analytics_key key) {
  if (key == PBL_ANALYTICS_KEY(connectivity_expected_time_ms)) {
    s_expected_timer = true;
  }
}

void sys_pbl_analytics_timer_stop(enum pbl_analytics_key key) {
  if (key == PBL_ANALYTICS_KEY(connectivity_expected_time_ms)) {
    s_expected_timer = false;
  }
}

static void prv_reset_log(void) {
  s_log[0] = '\0';
  s_event_count = 0;
}

#define STARTED                                                                             \
  "pbl_bt_start bt_link_init bt_advertising_init bt_gateway_init bt_local_id_handle_start " \
  "bt_battery_level_start bt_pairability_init bt_handsfree_handle_start"
#define STOPPED \
  "bt_battery_level_stop bt_handsfree_handle_stop bt_link_deinit bt_advertising_deinit pbl_bt_stop"

static void prv_init(void) {
  bt_ctl_init();
  prv_reset_log();
}

PBL_TEST_SETUP(bt_ctl) {
  s_root_keys_ret = 0;
  s_start_ret = 0;
  s_saved_airplane = false;
  s_saved_airplane_count = 0;
  s_expected_timer = false;
  prv_reset_log();
}

PBL_TEST_TEARDOWN(bt_ctl) {
  // Back to stopped, out of airplane mode.
  bt_ctl_set_airplane_mode_async(false);
  fake_sys_work_callbacks_invoke_pending();
  bt_ctl_set_enabled(false);
  fake_sys_work_callbacks_cleanup();
}

// Named to run first, before any init.
PBL_TEST(bt_ctl, a_before_init_nothing_changes) {
  bt_ctl_set_enabled(true);
  bt_ctl_set_airplane_mode_async(true);

  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_eq(s_saved_airplane_count, 0);
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
}

PBL_TEST(bt_ctl, init) {
  bt_ctl_init();

  pbl_test_assert_str_eq(s_log, "bt_dis_init bt_handsfree_init");
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
  pbl_test_assert(!bt_ctl_is_bluetooth_active());
  pbl_test_assert(!bt_ctl_is_airplane_mode_on());
}

PBL_TEST(bt_ctl, enable_starts_the_stack) {
  prv_init();

  bt_ctl_set_enabled(true);
  pbl_test_assert_str_eq(s_log, STARTED);
  pbl_test_assert(bt_ctl_is_bluetooth_running());
  pbl_test_assert(bt_ctl_is_bluetooth_active());
  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert(s_last_state.running);
  pbl_test_assert(!s_last_state.airplane);
  pbl_test_assert(s_expected_timer);

  // Once.
  prv_reset_log();
  bt_ctl_set_enabled(true);
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(bt_ctl, disable_stops_the_stack) {
  prv_init();
  bt_ctl_set_enabled(true);
  prv_reset_log();

  bt_ctl_set_enabled(false);
  pbl_test_assert_str_eq(s_log, STOPPED);
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert(!s_last_state.running);

  prv_reset_log();
  bt_ctl_set_enabled(false);
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(bt_ctl, airplane_mode) {
  prv_init();
  bt_ctl_set_enabled(true);
  prv_reset_log();

  bt_ctl_set_airplane_mode_async(true);
  // Saved and reported right away, applied later.
  pbl_test_assert(s_saved_airplane);
  pbl_test_assert(bt_ctl_is_airplane_mode_on());
  pbl_test_assert(!bt_ctl_is_bluetooth_active());
  pbl_test_assert(bt_ctl_is_bluetooth_running());
  pbl_test_assert_str_eq(s_log, "");

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_log, STOPPED);
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert(s_last_state.airplane);
  pbl_test_assert(!s_last_state.running);
  pbl_test_assert(!s_expected_timer);

  prv_reset_log();
  bt_ctl_set_airplane_mode_async(false);
  pbl_test_assert(!s_saved_airplane);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_log, STARTED);
  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert(!s_last_state.airplane);
  pbl_test_assert(s_last_state.running);
  pbl_test_assert(s_expected_timer);
}

PBL_TEST(bt_ctl, airplane_mode_changes_are_applied_once) {
  prv_init();
  bt_ctl_set_enabled(true);
  prv_reset_log();

  bt_ctl_set_airplane_mode_async(true);
  bt_ctl_set_airplane_mode_async(false);
  pbl_test_assert_eq(s_saved_airplane_count, 2);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  // Back where it was: nothing to do.
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_event_count, 0);
  pbl_test_assert(bt_ctl_is_bluetooth_running());

  // Another change schedules again.
  bt_ctl_set_airplane_mode_async(true);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_log, STOPPED);
}

PBL_TEST(bt_ctl, saved_airplane_mode_is_restored) {
  s_saved_airplane = true;
  prv_init();

  pbl_test_assert(bt_ctl_is_airplane_mode_on());
  bt_ctl_set_enabled(true);
  pbl_test_assert(!bt_ctl_is_bluetooth_active());
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(bt_ctl, no_start_without_root_keys) {
  s_root_keys_ret = -ENOENT;
  prv_init();

  bt_ctl_set_enabled(true);
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
  pbl_test_assert(bt_ctl_is_bluetooth_active());
  pbl_test_assert_eq(s_event_count, 0);

  // Tried again on the next change.
  s_root_keys_ret = 0;
  bt_ctl_set_enabled(true);
  pbl_test_assert_str_eq(s_log, STARTED);
  pbl_test_assert_eq(s_event_count, 1);
}

PBL_TEST(bt_ctl, stack_that_fails_to_start) {
  s_start_ret = -EIO;
  prv_init();

  bt_ctl_set_enabled(true);
  pbl_test_assert_str_eq(s_log, "pbl_bt_start");
  pbl_test_assert(!bt_ctl_is_bluetooth_running());
  pbl_test_assert_eq(s_event_count, 0);

  // Disabling has nothing to stop.
  prv_reset_log();
  bt_ctl_set_enabled(false);
  pbl_test_assert_str_eq(s_log, "");
}

PBL_TEST(bt_ctl, reset_restarts_the_stack) {
  prv_init();
  bt_ctl_set_enabled(true);
  prv_reset_log();

  bt_ctl_reset_bluetooth();
  pbl_test_assert_str_eq(s_log, "");
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_log, STOPPED " " STARTED);
  pbl_test_assert(bt_ctl_is_bluetooth_running());
  // Running before and after.
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(bt_ctl, reset_recovers_a_failed_start) {
  s_start_ret = -EIO;
  prv_init();
  bt_ctl_set_enabled(true);
  prv_reset_log();

  s_start_ret = 0;
  bt_ctl_reset_bluetooth();
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_log, STARTED);
  pbl_test_assert(bt_ctl_is_bluetooth_running());
  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert(s_last_state.running);
}

PBL_TEST(bt_ctl, no_reset_while_inactive) {
  prv_init();

  bt_ctl_reset_bluetooth();
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);

  bt_ctl_set_enabled(true);
  bt_ctl_set_airplane_mode_async(true);
  fake_sys_work_callbacks_invoke_pending();
  prv_reset_log();
  bt_ctl_reset_bluetooth();
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_str_eq(s_log, "");
}
