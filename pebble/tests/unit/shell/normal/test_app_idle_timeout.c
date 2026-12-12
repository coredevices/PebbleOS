/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fff.h>
#include <pbl_test.h>
#include <pebble/core/event_loop.h>
#include <pebble/shell/normal/app_idle_timeout.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/shell/system_shell.h>

// Stubs
/////////////////////////////////////////////////////////////////////////
#include <fake_work.h>

// When set, launcher task callbacks are held until prv_run_deferred() to model queueing
static bool s_defer_callbacks;
static CallbackEventCallback s_deferred_cb;
static void *s_deferred_data;

void launcher_task_add_callback(CallbackEventCallback callback, void *data) {
  if (s_defer_callbacks) {
    s_deferred_cb = callback;
    s_deferred_data = data;
    return;
  }
  callback(data);
}

static void prv_run_deferred(void) {
  s_defer_callbacks = false;
  s_deferred_cb(s_deferred_data);
}

const CompositorTransition *shell_get_watchface_compositor_animation(
    bool watchface_is_destination) {
  return nullptr;
}

FAKE_VOID_FUNC(watchface_launch_default, const CompositorTransition *);

// Module state under test
/////////////////////////////////////////////////////////////////////////
extern struct pbl_delayed_work s_timer;
extern bool s_app_started;
extern bool s_app_paused;
extern bool s_touch_held;

static bool prv_is_scheduled(void) {
  return fake_work_is_scheduled(&s_timer);
}

// Tests
/////////////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(app_idle_timeout) {
  RESET_FAKE(watchface_launch_default);
  s_defer_callbacks = false;
  app_idle_timeout_stop();
  s_app_paused = false;
  s_touch_held = false;
}

PBL_TEST_TEARDOWN(app_idle_timeout) {
  app_idle_timeout_stop();
  fake_work_cleanup();
}

PBL_TEST(app_idle_timeout, start_schedules) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);
  pbl_test_assert(prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, uses_requested_duration) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_MENU_MS);
  pbl_test_assert_eq(fake_work_timeout_ms(&s_timer), APP_IDLE_TIMEOUT_MENU_MS);

  app_idle_timeout_refresh();
  pbl_test_assert_eq(fake_work_timeout_ms(&s_timer), APP_IDLE_TIMEOUT_MENU_MS);
}

PBL_TEST(app_idle_timeout, set_duration_restarts) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_MENU_MS);
  app_idle_timeout_set_duration(APP_IDLE_TIMEOUT_BLUETOOTH_MS);
  pbl_test_assert_eq(fake_work_timeout_ms(&s_timer), APP_IDLE_TIMEOUT_BLUETOOTH_MS);
}

PBL_TEST(app_idle_timeout, set_duration_when_stopped_is_noop) {
  app_idle_timeout_set_duration(APP_IDLE_TIMEOUT_BLUETOOTH_MS);
  pbl_test_assert(!s_app_started);
  pbl_test_assert(!prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, set_duration_dropped_after_app_exit) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_MENU_MS);
  s_defer_callbacks = true;
  app_idle_timeout_set_duration(APP_IDLE_TIMEOUT_BLUETOOTH_MS);

  // The app exits and the next one starts before the queued change runs
  app_idle_timeout_stop();
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);
  prv_run_deferred();

  pbl_test_assert_eq(fake_work_timeout_ms(&s_timer), APP_IDLE_TIMEOUT_LAUNCHER_MS);
}

PBL_TEST(app_idle_timeout, touch_hold_halts_until_liftoff) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);

  app_idle_timeout_touch_down();
  pbl_test_assert(!prv_is_scheduled());

  app_idle_timeout_touch_up();
  pbl_test_assert(prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, refresh_during_hold_stays_halted) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);
  app_idle_timeout_touch_down();

  app_idle_timeout_refresh();
  pbl_test_assert(!prv_is_scheduled());

  app_idle_timeout_touch_up();
  pbl_test_assert(prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, hold_composes_with_focus_pause) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);

  // Focus lost mid-hold: liftoff must not restart the timer while paused.
  app_idle_timeout_touch_down();
  app_idle_timeout_pause();
  app_idle_timeout_touch_up();
  pbl_test_assert(!prv_is_scheduled());
  app_idle_timeout_resume();
  pbl_test_assert(prv_is_scheduled());

  // Focus regained mid-hold: resume must not restart the timer while held.
  app_idle_timeout_pause();
  app_idle_timeout_touch_down();
  app_idle_timeout_resume();
  pbl_test_assert(!prv_is_scheduled());
  app_idle_timeout_touch_up();
  pbl_test_assert(prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, liftoff_without_touchdown_is_harmless) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);
  app_idle_timeout_touch_up();
  pbl_test_assert(prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, start_during_hold_waits_for_liftoff) {
  app_idle_timeout_touch_down();
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);
  pbl_test_assert(!prv_is_scheduled());

  app_idle_timeout_touch_up();
  pbl_test_assert(prv_is_scheduled());
}

PBL_TEST(app_idle_timeout, expiry_launches_watchface) {
  app_idle_timeout_start(APP_IDLE_TIMEOUT_LAUNCHER_MS);
  fake_work_fire(&s_timer);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 1);
}
