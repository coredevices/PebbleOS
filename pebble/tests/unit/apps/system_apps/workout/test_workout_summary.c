/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_workout_app_includes.h"

#include <apps/normal/system/workout/summary.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/apps/system/workout/utils.h>
#include <pebble/graphics/draw/gcontext.h>

// Fakes
/////////////////////

uint16_t time_ms(time_t *tloc, uint16_t *out_ms) {
  return 0;
}

bool workout_service_is_workout_type_supported(ActivitySessionType type) {
  return true;
}

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(workout_summary) {
  // Setup graphics context
  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  framebuffer_clear(&s_fb);
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
  s_app_state_get_graphics_context = &s_ctx.gcontext;

  // Setup resources
  fake_spi_flash_init(0 /* offset */, 0x1000000 /* length */);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();

  // Setup content indicator
  ContentIndicatorsBuffer *buffer = content_indicator_get_current_buffer();
  content_indicator_init_buffer(buffer);
}

PBL_TEST_TEARDOWN(workout_summary) {
}

// Helpers
//////////////////////

static void prv_start_workout_cb(ActivitySessionType type) {
}
static ActivitySessionType s_selected_type;
static void prv_select_workout_cb(ActivitySessionType type) {
  s_selected_type = type;
}
extern void prv_cycle_activity(WorkoutSummaryWindow *window, int direction);

static void prv_create_window_and_render(ActivitySessionType activity_type) {
  Window *window = (Window *)workout_summary_window_create(activity_type, prv_start_workout_cb,
                                                           prv_select_workout_cb);
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
}

// Tests
//////////////////////

PBL_TEST(workout_summary, render_open_workout) {
  prv_create_window_and_render(ActivitySessionType_Open);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_walk) {
  prv_create_window_and_render(ActivitySessionType_Walk);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_run) {
  prv_create_window_and_render(ActivitySessionType_Run);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, cycle_activity_in_both_directions) {
  WorkoutSummaryWindow *window = workout_summary_window_create(
      ActivitySessionType_Run, prv_start_workout_cb, prv_select_workout_cb);
  prv_cycle_activity(window, 1);
  pbl_test_assert_eq(s_selected_type, ActivitySessionType_Walk);
  prv_cycle_activity(window, 1);
  pbl_test_assert_eq(s_selected_type, ActivitySessionType_Open);
  prv_cycle_activity(window, 1);
  pbl_test_assert_eq(s_selected_type, ActivitySessionType_Run);
  prv_cycle_activity(window, -1);
  pbl_test_assert_eq(s_selected_type, ActivitySessionType_Open);
  prv_cycle_activity(window, -1);
  pbl_test_assert_eq(s_selected_type, ActivitySessionType_Walk);
}
