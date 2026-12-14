/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <apps/prf/recovery_first_use/getting_started_button_combo.h>
#include <fff.h>
#include <pbl_test.h>

// Stubs
///////////////////////////////////////////////////////////////////////////////
#include <fake_work.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/click.h>
#include <pebble/graphics/ui/window.h>

FAKE_VOID_FUNC(mfg_enter_mfg_mode);

void mfg_enter_mfg_mode_and_launch_app(void) {
  mfg_enter_mfg_mode();
}

FAKE_VOID_FUNC(factory_reset, bool);

Window *spinner_ui_window_get(void) {
  return nullptr;
}

void app_window_stack_push(Window *window, bool animated) {
  return;
}

bool pbl_sys_work_call(void (*callback)(void *data), void *data) {
  callback(data);
  return true;
}

bool process_manager_call(PebbleTask task, pbl_work_call_fn_t callback, void *data) {
  callback(data);
  return true;
}

// Tests
///////////////////////////////////////////////////////////////////////////////

static GettingStartedButtonComboState s_state;

static bool s_select_cb_called;

static void prv_select_callback(void *data) {
  s_select_cb_called = true;
}

PBL_TEST_SETUP(getting_started_button_combo) {
  RESET_FAKE(mfg_enter_mfg_mode);
  RESET_FAKE(factory_reset);
  s_select_cb_called = false;

  getting_started_button_combo_init(&s_state, prv_select_callback);
}

PBL_TEST_TEARDOWN(getting_started_button_combo) {
  getting_started_button_combo_deinit(&s_state);
  fake_work_cleanup();
}

static struct pbl_delayed_work *prv_find_combo_timer(void) {
  return fake_work_get_next();
}

static void prv_press_button(ButtonId id) {
  getting_started_button_combo_button_pressed(&s_state, id);
}

static void prv_release_button(ButtonId id) {
  getting_started_button_combo_button_released(&s_state, id);
}

PBL_TEST(getting_started_button_combo, simple) {
  pbl_test_assert(!prv_find_combo_timer());

  prv_press_button(BUTTON_ID_UP);

  pbl_test_assert(!prv_find_combo_timer());

  prv_press_button(BUTTON_ID_SELECT);

  // Make sure we've waited the appropriate amount of time
  struct pbl_delayed_work *timer = prv_find_combo_timer();
  pbl_test_assert(timer);
  pbl_test_assert_eq(fake_work_timeout_ms(timer), 5000);

  // Pretend 5000ms have elapsed
  fake_work_fire(timer);

  // We now should be in mfg mode
  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 1);
}

PBL_TEST(getting_started_button_combo, push_and_release_other_button) {
  // Up (nothing) -> Up+Select (mfg) -> Up+Select+Down (nothing) -> Up+Select (mfg)
  prv_press_button(BUTTON_ID_UP);

  prv_press_button(BUTTON_ID_SELECT);

  prv_press_button(BUTTON_ID_DOWN);

  // We should have cancelled the timer
  pbl_test_assert(!prv_find_combo_timer());
  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 0);

  prv_release_button(BUTTON_ID_DOWN);

  // Make sure we've waited the appropriate amount of time
  struct pbl_delayed_work *timer = prv_find_combo_timer();
  pbl_test_assert(timer);
  pbl_test_assert_eq(fake_work_timeout_ms(timer), 5000);

  // Pretend 5000ms have elapsed
  fake_work_fire(timer);

  // We now should be in mfg mode
  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 1);
}

PBL_TEST(getting_started_button_combo, push_combo_and_release_one) {
  // Up (nothing) -> Up+Select (mfg) -> Up (nothing) -> Up+Select (mfg)
  prv_press_button(BUTTON_ID_UP);

  prv_press_button(BUTTON_ID_SELECT);

  prv_release_button(BUTTON_ID_SELECT);

  // We should have cancelled the timer
  pbl_test_assert(!prv_find_combo_timer());
  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 0);

  prv_press_button(BUTTON_ID_SELECT);

  // Make sure we've waited the appropriate amount of time
  struct pbl_delayed_work *timer = prv_find_combo_timer();
  pbl_test_assert(timer);
  pbl_test_assert_eq(fake_work_timeout_ms(timer), 5000);

  // Pretend 5000ms have elapsed
  fake_work_fire(timer);

  // We now should be in mfg mode
  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 1);
}

PBL_TEST(getting_started_button_combo, push_complex_and_release_to_simple) {
  // Up (nothing) -> Up+Select (mfg mode) -> Select (show version)

  prv_press_button(BUTTON_ID_UP);

  prv_press_button(BUTTON_ID_SELECT);

  prv_release_button(BUTTON_ID_UP);

  // Now we're just holding down, which is a different combo

  struct pbl_delayed_work *timer = prv_find_combo_timer();
  pbl_test_assert(timer);
  pbl_test_assert_eq(fake_work_timeout_ms(timer), 5000);

  fake_work_fire(timer);

  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 0);
  pbl_test_assert(s_select_cb_called);
}

PBL_TEST(getting_started_button_combo, push_complex_and_release_to_simple_and_back_to_complex) {
  // Just up (nothing) -> Up+Select (mfg mode) -> Select (show version) -> Up+Select (mfg mode)

  prv_press_button(BUTTON_ID_UP);

  prv_press_button(BUTTON_ID_SELECT);

  prv_release_button(BUTTON_ID_UP);

  prv_press_button(BUTTON_ID_UP);

  struct pbl_delayed_work *timer = prv_find_combo_timer();
  pbl_test_assert(timer);
  pbl_test_assert_eq(fake_work_timeout_ms(timer), 5000);

  fake_work_fire(timer);

  pbl_test_assert_eq(mfg_enter_mfg_mode_fake.call_count, 1);
  pbl_test_assert_eq(factory_reset_fake.call_count, 0);
}
