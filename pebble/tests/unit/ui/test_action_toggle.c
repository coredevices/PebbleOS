/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/app_exit_reason.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/action_toggle.h>
#include <pebble/ui/kino/reel.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_graphics_context.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

// Stubs
/////////////////////

#include <stubs_buffer.h>

AnimationProgress animation_timing_scaled(AnimationProgress time_normalized,
                                          AnimationProgress interval_start,
                                          AnimationProgress interval_end) {
  return interval_end;
}

KinoReel *kino_reel_scale_segmented_create(KinoReel *from_reel, bool take_ownership,
                                           GRect screen_frame) {
  return nullptr;
}

void kino_reel_scale_segmented_set_deflate_effect(KinoReel *reel, int16_t expand) {
}

bool kino_reel_scale_segmented_set_delay_by_distance(KinoReel *reel, GPoint target) {
  return false;
}

void kino_reel_transform_set_from_frame(KinoReel *reel, GRect from) {
}

void kino_reel_transform_set_transform_duration(KinoReel *reel, uint32_t duration) {
}

static Window *s_window;

void app_exit_reason_set(AppExitReason exit_reason) {
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

void window_stack_push(WindowStack *window_stack, Window *window, bool animated) {
  s_window = window;
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(action_toggle) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_graphics_context_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(action_toggle) {
}

// Helpers
////////////////////////////////////

static bool prv_get_state(void *context) {
  return *(bool *)context;
}

static void prv_set_state(bool enabled, void *context) {
}

static const ActionToggleImpl s_impl = {
  .window_name = "Quiet Time",
  .prompt_icon = RESOURCE_ID_QUIET_TIME_MOUSE,
  .result_icon = RESOURCE_ID_QUIET_TIME_MOUSE,
  .prompt_enable_message = "Start Quiet Time?",
  .prompt_disable_message = "End Quiet Time?",
  .result_enable_message = "Quiet Time\nStarted",
  .result_disable_message = "Quiet Time\nEnded",
  .result_icon_static = true,
  .callbacks = {
    .get_state = prv_get_state,
    .set_state = prv_set_state,
  },
};

static void prv_push_and_render(bool enabled, ActionTogglePrompt prompt) {
  action_toggle_push(&(ActionToggleConfig){
    .impl = &s_impl,
    .context = &enabled,
    .prompt = prompt,
  });
  window_set_on_screen(s_window, true, true);
  window_render(s_window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(action_toggle, prompt_enable) {
  prv_push_and_render(false, ActionTogglePrompt_Prompt);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(action_toggle, prompt_enable_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_push_and_render(false, ActionTogglePrompt_Prompt);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(action_toggle, result_disable) {
  prv_push_and_render(true, ActionTogglePrompt_NoPrompt);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(action_toggle, result_disable_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_push_and_render(true, ActionTogglePrompt_NoPrompt);
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
