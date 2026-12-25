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

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

static const ActivitySessionType *s_recent;
static bool s_hrm_is_present;

PBL_TEST_SETUP(workout_summary) {
  s_recent = nullptr;
  s_hrm_is_present = true;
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

bool activity_is_hrm_present(void) {
  return s_hrm_is_present;
}

ActivitySessionType activity_prefs_get_recent_workout(unsigned index) {
  return (s_recent && index < 4) ? s_recent[index] : ActivitySessionType_None;
}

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

PBL_TEST(workout_summary, render_cycling) {
  prv_create_window_and_render(ActivitySessionType_Cycling);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_strength) {
  prv_create_window_and_render(ActivitySessionType_Strength);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_swimming) {
  prv_create_window_and_render(ActivitySessionType_Swimming);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_skiing) {
  prv_create_window_and_render(ActivitySessionType_Skiing);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_pickleball) {
  prv_create_window_and_render(ActivitySessionType_Pickleball);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_tennis) {
  prv_create_window_and_render(ActivitySessionType_Tennis);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_boxing) {
  prv_create_window_and_render(ActivitySessionType_Boxing);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, render_rowing) {
  prv_create_window_and_render(ActivitySessionType_Rowing);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, cycle_activity_in_both_directions) {
  const ActivitySessionType types[] = {
    ActivitySessionType_Run,        ActivitySessionType_Walk,     ActivitySessionType_Cycling,
    ActivitySessionType_Strength,   ActivitySessionType_Swimming, ActivitySessionType_Skiing,
    ActivitySessionType_Pickleball, ActivitySessionType_Tennis,   ActivitySessionType_Boxing,
    ActivitySessionType_Rowing,     ActivitySessionType_Open,
  };
  const int count = PBL_ARRAY_SIZE(types);
  WorkoutSummaryWindow *window = workout_summary_window_create(
      ActivitySessionType_Run, prv_start_workout_cb, prv_select_workout_cb);
  for (int i = 1; i <= count; i++) {
    prv_cycle_activity(window, 1);
    pbl_test_assert_eq(s_selected_type, types[i % count]);
  }
  for (int i = count - 1; i >= 0; i--) {
    prv_cycle_activity(window, -1);
    pbl_test_assert_eq(s_selected_type, types[i]);
  }
}

PBL_TEST(workout_summary, recent_types_come_first) {
  const ActivitySessionType recent[] = {
    ActivitySessionType_Pickleball,
    99, // from a newer firmware
    ActivitySessionType_Swimming,
    ActivitySessionType_Open,
  };
  s_recent = recent;
  const ActivitySessionType types[] = {
    ActivitySessionType_Pickleball, ActivitySessionType_Swimming, ActivitySessionType_Open,
    ActivitySessionType_Run,        ActivitySessionType_Walk,     ActivitySessionType_Cycling,
    ActivitySessionType_Strength,   ActivitySessionType_Skiing,   ActivitySessionType_Tennis,
    ActivitySessionType_Boxing,     ActivitySessionType_Rowing,
  };
  const int count = PBL_ARRAY_SIZE(types);
  // Opens on the latest
  WorkoutSummaryWindow *window = workout_summary_window_create(
      ActivitySessionType_None, prv_start_workout_cb, prv_select_workout_cb);
  for (int i = 1; i <= count; i++) {
    prv_cycle_activity(window, 1);
    pbl_test_assert_eq(s_selected_type, types[i % count]);
  }
}

PBL_TEST(workout_summary, render_recent) {
  const ActivitySessionType recent[4] = {
    ActivitySessionType_Pickleball, ActivitySessionType_Swimming
  };
  s_recent = recent;
  prv_create_window_and_render(ActivitySessionType_None);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_summary, no_heart_rate_types_without_sensor) {
  s_hrm_is_present = false;
  const ActivitySessionType recent[4] = {
    ActivitySessionType_Pickleball, ActivitySessionType_Swimming
  };
  s_recent = recent;
  const ActivitySessionType types[] = {
    ActivitySessionType_Swimming, ActivitySessionType_Run, ActivitySessionType_Walk,
    ActivitySessionType_Open
  };
  const int count = PBL_ARRAY_SIZE(types);
  // Hidden types can't be the first one either
  WorkoutSummaryWindow *window = workout_summary_window_create(
      ActivitySessionType_Cycling, prv_start_workout_cb, prv_select_workout_cb);
  for (int i = 1; i <= 2 * count; i++) {
    prv_cycle_activity(window, 1);
    pbl_test_assert_eq(s_selected_type, types[i % count]);
  }
  prv_cycle_activity(window, -1);
  pbl_test_assert_eq(s_selected_type, types[count - 1]);
}

PBL_TEST(workout_summary, render_no_hrm) {
  s_hrm_is_present = false;
  prv_create_window_and_render(ActivitySessionType_Swimming);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
