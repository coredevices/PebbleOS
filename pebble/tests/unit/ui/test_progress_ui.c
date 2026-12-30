/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/app.h>
#include <pebble/apps/core/progress_ui.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/resource/resource.h>
#include <pebble/services/firmware_update.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static Window *s_window;
static ProgressUIAppArgs s_args;
static ProcessContext s_process_context;
static FirmwareUpdateStatus s_status;

void app_window_stack_push(Window *window, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

// The finished and resetting dialogs, pushed on top of the progress window
void window_stack_push(WindowStack *window_stack, Window *window, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

void app_event_loop(void) {
  window_render(s_window, fake_graphics_context_get_context());
}

ProcessContext *app_manager_get_task_context(void) {
  return &s_process_context;
}

FirmwareUpdateStatus firmware_update_current_status(void) {
  return s_status;
}

unsigned int firmware_update_get_percent_progress(void) {
  return 60;
}

void launcher_block_popups(bool ignore) {
}

// Only the status bar asks, which no dialog here shows
void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(progress_ui) {
  s_window = nullptr;
  s_status = FirmwareUpdateRunning;
  s_args = (ProgressUIAppArgs){.progress_source = PROGRESS_UI_SOURCE_FW_UPDATE};
  s_process_context = (ProcessContext){.args = &s_args};
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(progress_ui) {
}

// Helpers
////////////////////////////////////

static void prv_launch(void) {
  progress_ui_app_get_info()->main_func();
}

// Tests
////////////////////////////////////

PBL_TEST(progress_ui, updating) {
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_ui, updating_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_ui, failed) {
  s_status = FirmwareUpdateFailed;
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_ui, failed_dark_mode) {
  s_status = FirmwareUpdateFailed;
  system_theme_set_dark_mode(true);
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_ui, resetting) {
  s_args.progress_source = PROGRESS_UI_SOURCE_FACTORY_RESET;
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_ui, resetting_dark_mode) {
  s_args.progress_source = PROGRESS_UI_SOURCE_FACTORY_RESET;
  system_theme_set_dark_mode(true);
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
