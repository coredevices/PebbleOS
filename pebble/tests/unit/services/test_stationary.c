/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/applib/accel_service_private.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/input_buttons.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/runlevel.h>
#include <pebble/services/stationary.h>
#include <pebble/shell/prefs.h>

#define WAIT_MINUTES 30U
#define PEEK_MINUTES 5U

// ---- fakes -------------------------------------------------------------------

static bool s_prefs_enabled;
static bool s_usb_connected;
// Kept across tests, as the service keeps the last position it saw
static AccelData s_position = {.z = -1000};
static RunLevel s_runlevel;
static int s_runlevel_sets;

bool shell_prefs_get_stationary_enabled(void) {
  return s_prefs_enabled;
}

void shell_prefs_set_stationary_enabled(bool enabled) {
  s_prefs_enabled = enabled;
}

bool battery_is_usb_connected(void) {
  return s_usb_connected;
}

int sys_accel_manager_peek(AccelData *accel_data) {
  *accel_data = s_position;
  return 0;
}

void services_set_runlevel(RunLevel runlevel) {
  s_runlevel = runlevel;
  s_runlevel_sets++;
}

#define MAX_CALLBACKS 8

static struct {
  pbl_work_call_fn_t cb;
  void *data;
} s_callbacks[MAX_CALLBACKS];
static int s_num_callbacks;

void main_work_call(pbl_work_call_fn_t callback, void *data) {
  pbl_test_assert(s_num_callbacks < MAX_CALLBACKS);
  s_callbacks[s_num_callbacks].cb = callback;
  s_callbacks[s_num_callbacks].data = data;
  s_num_callbacks++;
}

static void prv_run_launcher(void) {
  for (int i = 0; i < s_num_callbacks; i++) {
    s_callbacks[i].cb(s_callbacks[i].data);
  }
  s_num_callbacks = 0;
}

struct pbl_wire_channel button_chan;

static struct pbl_wire_subscriber *s_button_info;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert(subscriber->chan == &button_chan);
  s_button_info = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  if (s_button_info == subscriber) {
    s_button_info = nullptr;
  }
}

static AccelServiceState s_session;
static bool s_session_open;
static AccelTapHandler s_shake_handler;
static bool s_high_sensitivity;

AccelServiceState *accel_session_create(void) {
  pbl_test_assert(!s_session_open);
  s_session_open = true;
  return &s_session;
}

void accel_session_delete(AccelServiceState *session) {
  pbl_test_assert(session == &s_session);
  s_session_open = false;
}

void accel_session_shake_subscribe(AccelServiceState *session, AccelTapHandler handler) {
  s_shake_handler = handler;
}

void accel_session_shake_unsubscribe(AccelServiceState *session) {
  s_shake_handler = nullptr;
}

void accel_enable_high_sensitivity(bool high_sensitivity) {
  s_high_sensitivity = high_sensitivity;
}

// ---- helpers -----------------------------------------------------------------

static struct pbl_wallclock_work *prv_check_timer(void) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_fake_wallclock_started); i++) {
    if (s_fake_wallclock_started[i] != nullptr) {
      return s_fake_wallclock_started[i];
    }
  }
  return nullptr;
}

// A minute passes with the watch where it is
static void prv_minute(void) {
  fake_wallclock_work_advance(60U, 1U);
  prv_run_launcher();
}

static void prv_minutes(uint32_t n) {
  while (n-- > 0U) {
    prv_minute();
  }
}

static void prv_move(void) {
  s_position.x += 100;
}

static bool prv_is_stationary(void) {
  return s_session_open && s_shake_handler != nullptr && s_high_sensitivity &&
         s_runlevel == RunLevel_Stationary;
}

static void prv_enable(void) {
  stationary_run_level_enable(true);
  prv_run_launcher();
}

static void prv_enter_stationary(void) {
  prv_enable();
  prv_minutes(WAIT_MINUTES + 1U);
  pbl_test_assert(prv_is_stationary());
}

static void prv_button(bool down) {
  pbl_test_assert(s_button_info != nullptr);
  s_button_info->fn(button_event_pack((struct button_event){.id = BUTTON_ID_SELECT, .down = down}),
                    s_button_info->context);
}

static void prv_press_button(void) {
  prv_button(true);
}

PBL_TEST_SETUP(stationary) {
  s_prefs_enabled = true;
  s_usb_connected = false;
  s_runlevel = RunLevel_Normal;
  s_runlevel_sets = 0;
  s_num_callbacks = 0;
  stationary_init();
}

PBL_TEST_TEARDOWN(stationary) {
  stationary_run_level_enable(false);
  prv_run_launcher();
  pbl_test_assert(s_button_info == nullptr);
  pbl_test_assert(!s_session_open);
  pbl_test_assert(prv_check_timer() == nullptr);
  fake_wallclock_work_cleanup();
}

// ---- tests -------------------------------------------------------------------

PBL_TEST(stationary, disabled_until_the_run_level_allows_it) {
  pbl_test_assert(prv_check_timer() == nullptr);
  pbl_test_assert(s_button_info == nullptr);

  prv_enable();

  pbl_test_assert(s_button_info != nullptr);
  pbl_test_assert(prv_check_timer() != nullptr);
  pbl_test_assert_eq(prv_check_timer()->unit_ms, 60000U);
  pbl_test_assert_eq(prv_check_timer()->every, 1U);
  pbl_test_assert_eq(s_runlevel_sets, 0);
}

PBL_TEST(stationary, same_run_level_does_nothing) {
  prv_enable();

  stationary_run_level_enable(true);
  pbl_test_assert_eq(s_num_callbacks, 0);
}

PBL_TEST(stationary, sleeps_after_half_an_hour_still) {
  prv_enable();

  prv_minutes(WAIT_MINUTES);
  pbl_test_assert(!s_session_open);
  pbl_test_assert_eq(s_runlevel_sets, 0);

  prv_minute();
  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, motion_restarts_the_count) {
  prv_enable();

  prv_minutes(WAIT_MINUTES);
  prv_move();
  prv_minute();
  prv_minutes(WAIT_MINUTES);
  pbl_test_assert(!s_session_open);

  prv_minute();
  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, small_motion_counts_as_still) {
  prv_enable();

  for (uint32_t i = 0U; i <= WAIT_MINUTES; i++) {
    // Below the idle threshold over all axes
    s_position.x += (i % 2U) ? 16 : -16;
    s_position.y += (i % 2U) ? 16 : -16;
    s_position.z += (i % 2U) ? 17 : -17;
    prv_minute();
  }

  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, button_restarts_the_count) {
  prv_enable();

  prv_minutes(WAIT_MINUTES);
  prv_press_button();
  prv_minutes(WAIT_MINUTES);
  pbl_test_assert(!s_session_open);

  prv_minute();
  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, tap_wakes_up_to_peek) {
  prv_enter_stationary();

  s_shake_handler(ACCEL_AXIS_X, 1);

  pbl_test_assert(!s_session_open);
  pbl_test_assert(!s_high_sensitivity);
  pbl_test_assert_eq(s_runlevel, RunLevel_Normal);

  // Back to sleep after a short while still
  prv_minutes(PEEK_MINUTES);
  pbl_test_assert(!s_session_open);
  prv_minute();
  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, button_wakes_up_to_peek) {
  prv_enter_stationary();

  prv_press_button();

  pbl_test_assert(!s_session_open);
  pbl_test_assert_eq(s_runlevel, RunLevel_Normal);
}

PBL_TEST(stationary, button_wakes_up_only_when_pressed) {
  prv_enter_stationary();

  prv_button(false);

  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, motion_while_peeking_wakes_up) {
  prv_enter_stationary();
  stationary_wake_up();
  pbl_test_assert(!s_session_open);

  prv_move();
  prv_minute();

  // Awake: the full wait again
  prv_minutes(WAIT_MINUTES);
  pbl_test_assert(!s_session_open);
  prv_minute();
  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, charging_disables_it) {
  prv_enable();

  s_usb_connected = true;
  stationary_handle_battery_connection_change_event();

  pbl_test_assert(s_button_info == nullptr);
  pbl_test_assert(prv_check_timer() == nullptr);

  s_usb_connected = false;
  stationary_handle_battery_connection_change_event();
  pbl_test_assert(s_button_info != nullptr);
  pbl_test_assert(prv_check_timer() != nullptr);
}

PBL_TEST(stationary, charging_while_stationary_wakes_up) {
  prv_enter_stationary();

  s_usb_connected = true;
  stationary_handle_battery_connection_change_event();

  pbl_test_assert(!s_session_open);
  pbl_test_assert(!s_high_sensitivity);
  pbl_test_assert_eq(s_runlevel, RunLevel_Normal);
  pbl_test_assert(s_button_info == nullptr);
  pbl_test_assert(prv_check_timer() == nullptr);
}

PBL_TEST(stationary, charging_while_peeking_disables_it) {
  prv_enter_stationary();
  prv_press_button();

  s_usb_connected = true;
  stationary_handle_battery_connection_change_event();

  pbl_test_assert(s_button_info == nullptr);
  pbl_test_assert(prv_check_timer() == nullptr);
}

PBL_TEST(stationary, preference_turns_it_off_and_on) {
  prv_enable();

  stationary_set_enabled(false);
  pbl_test_assert(!stationary_get_enabled());
  stationary_handle_prefs_changed();
  prv_run_launcher();
  pbl_test_assert(prv_check_timer() == nullptr);

  // Waking up does nothing while off
  stationary_wake_up();
  pbl_test_assert(prv_check_timer() == nullptr);

  stationary_set_enabled(true);
  pbl_test_assert(stationary_get_enabled());
  stationary_handle_prefs_changed();
  prv_run_launcher();
  pbl_test_assert(prv_check_timer() != nullptr);
}

PBL_TEST(stationary, preference_off_keeps_it_off) {
  s_prefs_enabled = false;

  prv_enable();

  pbl_test_assert(prv_check_timer() == nullptr);
  pbl_test_assert(s_button_info == nullptr);
}

PBL_TEST(stationary, staying_still_while_stationary_stays) {
  prv_enter_stationary();

  prv_minutes(10U);
  stationary_handle_prefs_changed();
  prv_run_launcher();

  pbl_test_assert(prv_is_stationary());
}

PBL_TEST(stationary, waking_while_awake_or_disabled_is_harmless) {
  prv_enable();
  stationary_wake_up();
  pbl_test_assert(!s_session_open);
  pbl_test_assert(prv_check_timer() != nullptr);

  // Disabled by the charger, but allowed by the preference and the run level
  s_usb_connected = true;
  stationary_handle_battery_connection_change_event();
  stationary_wake_up();
  pbl_test_assert(!s_session_open);
  pbl_test_assert(prv_check_timer() == nullptr);
}

PBL_TEST(stationary, peeking_and_enabled_again_keeps_peeking) {
  prv_enter_stationary();
  prv_press_button();

  stationary_handle_prefs_changed();
  prv_run_launcher();

  pbl_test_assert(!s_session_open);
  prv_minutes(PEEK_MINUTES + 1U);
  pbl_test_assert(prv_is_stationary());
}
