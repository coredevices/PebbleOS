/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/apps/system/settings/quick_launch_setup_menu.h>
#include <pebble/popups/timeline/peek.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/compositor/compositor_transitions.h>
#include <pebble/shell/normal/quick_launch.h>
#include <pebble/shell/normal/watchface.h>

// Stubs
/////////////////////////////////////////////////////////////////////////
#include <fake_app_timer.h>

#define APP_HOLD_BACK    (101)
#define APP_HOLD_UP      (102)
#define APP_COMBO_BACKUP (103)

static ProcessContext s_context = {.closing_state = ProcessRunState_Running};
static AppInstallId s_launched[8];
static int s_launch_count;

ProcessContext *app_manager_get_task_context(void) {
  return &s_context;
}

void app_manager_put_launch_app_event(const AppLaunchEventConfig *config) {
  s_launched[s_launch_count++] = config->id;
}

bool quick_launch_is_enabled(ButtonId button) {
  return true;
}

AppInstallId quick_launch_get_app(ButtonId button) {
  return (button == BUTTON_ID_BACK) ? APP_HOLD_BACK : APP_HOLD_UP;
}

bool quick_launch_combo_back_up_is_enabled(void) {
  return true;
}

AppInstallId quick_launch_combo_back_up_get_app(void) {
  return APP_COMBO_BACKUP;
}

bool quick_launch_single_click_is_enabled(ButtonId button) {
  return false;
}

bool quick_launch_combo_up_down_is_enabled(void) {
  return false;
}

const PebbleProcessMd *quick_launch_setup_get_app_info(void) {
  static const PebbleProcessMd s_md;
  return &s_md;
}

void app_manager_set_minimum_run_level(ProcessAppRunLevel run_level) {
}

void timeline_peek_dismiss(void) {
}

void timeline_peek_get_item_id(TimelineItemId *item_id_out) {
}

bool timeline_peek_is_first_event(void) {
  return true;
}

bool timeline_peek_is_future_empty(void) {
  return true;
}

const CompositorTransition *compositor_peek_transition_timeline_get(void) {
  return nullptr;
}

static void prv_fire_timers(void) {
  while (s_fake_app_timer_head) {
    app_timer_trigger((AppTimer *)(uintptr_t)s_fake_app_timer_head->timer_id);
  }
}

// Tests
/////////////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(watchface) {
  fake_app_timer_init();
  watchface_init();
  s_launch_count = 0;
}

PBL_TEST_TEARDOWN(watchface) {
  fake_app_timer_deinit();
}

// Back pressed while Select's click launches the menu: its release goes to the menu
PBL_TEST(watchface, back_held_into_app_switch_does_not_hold_launch) {
  watchface_handle_button(BUTTON_ID_SELECT, true);
  watchface_handle_button(BUTTON_ID_BACK, true);
  watchface_handle_button(BUTTON_ID_SELECT, false);
  pbl_test_assert_eq(s_launch_count, 1);

  watchface_reset_click_manager();
  prv_fire_timers();
  pbl_test_assert_eq(s_launch_count, 1);
}

// The lost Back release must not turn the next Up hold into the Back+Up combo
PBL_TEST(watchface, reset_forgets_held_buttons) {
  watchface_handle_button(BUTTON_ID_BACK, true);
  watchface_reset_click_manager();

  watchface_handle_button(BUTTON_ID_UP, true);
  prv_fire_timers();
  pbl_test_assert_eq(s_launch_count, 1);
  pbl_test_assert_eq(s_launched[0], APP_HOLD_UP);
}
