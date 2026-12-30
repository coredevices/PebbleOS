/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_workout_app_includes.h"

#include <pbl/kernel/types.h>
#include <pbl/util/units.h>

#include <apps/normal/system/workout/active.h>
#include <apps/normal/system/workout/data.h>
#include <apps/normal/system/workout/dialog.h>
#include <apps/normal/system/workout/hr_history.h>
#include <apps/normal/system/workout/workout.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/services/activity/health_util.h>
#include <pebble/shell/prefs.h>

// Only boards with a heart rate sensor build with CONFIG_SERVICE_HRM.
#ifdef CONFIG_SERVICE_HRM
static const bool s_has_hrm = true;
#else
static const bool s_has_hrm = false;
#endif

bool s_hrm_is_present;
static UnitsDistance s_distance_units;

UnitsDistance shell_prefs_get_units_distance(void) {
  return s_distance_units;
}

// Fakes
/////////////////////
// Render every animation at its end state.
Animation *animation_create(void) {
  return nullptr;
}

extern void prv_cycle_scrollable_metrics(WorkoutActiveWindow *active_window);
extern void prv_finish_workout(WorkoutActiveWindow *active_window);
extern void prv_update_timer_callback(void *data);
extern void prv_record_hr_sample(WorkoutActiveWindow *window);
extern void prv_set_hr_plot(WorkoutActiveWindow *window, bool visible, bool animated);

bool activity_is_hrm_present(void) {
  return s_hrm_is_present;
}

uint16_t time_ms(time_t *tloc, uint16_t *out_ms) {
  return 0;
}

void workout_push_summary_window(void) {
  return;
}

static WorkoutData s_workout_data;

static WorkoutController s_workout_controller = {
  .is_paused = workout_service_is_paused,
  .pause = workout_service_pause_workout,
  .stop = workout_service_stop_workout,
  .update_data = workout_data_update,
  .metric_to_string = workout_data_fill_metric_value,
  .get_metric_value = workout_data_get_metric_value,
  .get_hr_samples = workout_data_get_hr_samples,
  .get_distance_string = health_util_get_distance_string,
};

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(workout_active) {
  workout_service_set_active_kcalories(0);
  workout_service_set_avg_hr(0);
  workout_service_set_hr_samples(0);
  s_distance_units = UnitsDistance_Miles;
  s_hrm_is_present = s_has_hrm;
  workout_service_pause_workout(false);
  workout_service_stop_workout();
  display_orientation_set_left(false);

  s_workout_data = (WorkoutData){};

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

PBL_TEST_TEARDOWN(workout_active) {
}

// Helpers
//////////////////////

static void prv_create_window_and_render(WorkoutActiveWindow *active_window,
                                         int secondary_metric_idx) {
  for (int i = 0; i < secondary_metric_idx; i++) {
    prv_cycle_scrollable_metrics(active_window);
  }

  Window *window = (Window *)active_window;
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
}

// Workout Tests
//////////////////////

PBL_TEST(workout_active, workout_render_no_data) {
  s_workout_data = (WorkoutData){};
  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_walk) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 84,
    .distance_m = 1234,
    .avg_pace = health_util_get_pace(84, 1234),
    .bpm = 71,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Walk, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_walk_no_hrm) {
  s_hrm_is_present = false;

  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 84,
    .distance_m = 1234,
    .avg_pace = health_util_get_pace(84, 1234),
    .bpm = 71,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Walk, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_run) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 84,
    .distance_m = 1234,
    .avg_pace = health_util_get_pace(84, 1234),
    .bpm = 71,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_run_no_hrm) {
  s_hrm_is_present = false;

  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 84,
    .distance_m = 1234,
    .avg_pace = health_util_get_pace(84, 1234),
    .bpm = 71,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_open_workout) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .steps = 0,
    .duration_s = 84,
    .distance_m = 0,
    .avg_pace = health_util_get_pace(84, 0),
    .bpm = 92,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Open, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_open_workout_no_hrm) {
  s_hrm_is_present = false;

  s_workout_data = (WorkoutData){
    .steps = 0,
    .duration_s = 84,
    .distance_m = 0,
    .avg_pace = health_util_get_pace(84, 0),
    .bpm = 92,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Open, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_stepless_workout(ActivitySessionType type) {
  s_workout_data = (WorkoutData){
    .steps = 486,
    .duration_s = 2538,
    .bpm = 138,
    .avg_bpm = 131,
    .hr_zone = 2,
    .active_kcal = 312,
  };
  WorkoutActiveWindow *active_window =
      workout_active_create_for_activity_type(type, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
}

PBL_TEST(workout_active, workout_render_pickleball) {
  prv_render_stepless_workout(ActivitySessionType_Pickleball);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_swimming) {
  prv_render_stepless_workout(ActivitySessionType_Swimming);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_cycling_no_hrm) {
  s_hrm_is_present = false;
  prv_render_stepless_workout(ActivitySessionType_Cycling);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

// An Open workout has three pages plus the chart, so four page dots.
PBL_TEST(workout_active, workout_render_open_workout_heart_plot) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){.duration_s = 60, .bpm = 120};
  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Open, &s_workout_data, &s_workout_controller);
  prv_record_hr_sample(active_window);
  for (int i = 0; i < 2; i++) {
    prv_cycle_scrollable_metrics(active_window);
  }
  prv_set_hr_plot(active_window, true, false);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_hr_zone_1) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 789,
    .distance_m = 234,
    .avg_pace = health_util_get_pace(789, 234),
    .bpm = 148,
    .hr_zone = 1,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_hr_zone_2) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 789,
    .distance_m = 234,
    .avg_pace = health_util_get_pace(789, 234),
    .bpm = 167,
    .hr_zone = 2,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_hr_zone_3) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .steps = 567,
    .duration_s = 789,
    .distance_m = 234,
    .avg_pace = health_util_get_pace(789, 234),
    .bpm = 197,
    .hr_zone = 3,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_very_slow_pace) {
  s_workout_data = (WorkoutData){
    .steps = 0,
    .duration_s = PBL_SEC_PER_HOUR,
    .distance_m = 1609,
    .avg_pace = health_util_get_pace(PBL_SEC_PER_HOUR, 1609),
    .bpm = 0,
    .hr_zone = 0,
  };

  WorkoutActiveWindow *active_window = workout_active_create_for_activity_type(
      ActivitySessionType_Walk, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(active_window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_paused) {
  s_workout_data = (WorkoutData){.duration_s = 754, .distance_m = 2400, .avg_pace = 314};
  workout_service_pause_workout(true);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_completed) {
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(3210, 754, 2400, 148, HRZone_Zone2);
  workout_service_set_active_kcalories(125);
  workout_service_set_avg_hr(142);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_finish_workout(window);
  pbl_test_assert(!workout_service_is_workout_ongoing());
  pbl_test_assert_eq(s_workout_data.duration_s, 754);
  pbl_test_assert_eq(s_workout_data.distance_m, 2400);
  pbl_test_assert_eq(s_workout_data.active_kcal, 125);
  pbl_test_assert_eq(s_workout_data.avg_bpm, 142);
  workout_service_set_current_workout_info(0, 0, 0, 0, HRZone_Zone0);
  workout_service_set_active_kcalories(0);
  workout_service_set_avg_hr(0);
  prv_update_timer_callback(window);
  pbl_test_assert_eq(s_workout_data.active_kcal, 125);
  pbl_test_assert_eq(s_workout_data.avg_bpm, 142);
  pbl_test_assert_eq(s_workout_data.duration_s, 754);
  pbl_test_assert_eq(s_workout_data.distance_m, 2400);
  prv_create_window_and_render(window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_long_values) {
  s_workout_data = (WorkoutData){
    .duration_s = 45296,
    .distance_m = 123456,
    .steps = 123456,
    .avg_pace = 367,
    .bpm = 148
  };
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, new_workout_clears_previous_pace) {
  s_workout_data.avg_pace = 300;
  workout_service_set_current_workout_info(0, 0, 0, 0, HRZone_Zone0);
  workout_data_update(&s_workout_data);
  pbl_test_assert_eq(s_workout_data.avg_pace, 300);
  workout_service_start_workout(ActivitySessionType_Run);
  workout_data_update(&s_workout_data);
  pbl_test_assert_eq(s_workout_data.avg_pace, 0);
}

// Once the service has no workout, the data keeps its last values.
PBL_TEST(workout_active, update_keeps_data_after_service_stopped) {
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(3210, 754, 2400, 148, HRZone_Zone2);
  workout_service_set_active_kcalories(125);
  workout_data_update(&s_workout_data);
  pbl_test_assert_eq(s_workout_data.active_kcal, 125);
  workout_service_stop_workout();
  workout_service_set_current_workout_info(0, 0, 0, 0, HRZone_Zone0);
  workout_service_set_active_kcalories(0);
  workout_data_update(&s_workout_data);
  pbl_test_assert_eq(s_workout_data.duration_s, 754);
  pbl_test_assert_eq(s_workout_data.distance_m, 2400);
  pbl_test_assert_eq(s_workout_data.active_kcal, 125);
}

PBL_TEST(workout_active, derived_metrics_and_units) {
  WorkoutData data = {.duration_s = 1800, .distance_m = 5000, .steps = 4500};
  pbl_test_assert_eq(10000, workout_data_get_metric_value(WorkoutMetricType_AvgSpeed, &data));
  pbl_test_assert_eq(150, workout_data_get_metric_value(WorkoutMetricType_AvgCadence, &data));
  char text[24];
  s_distance_units = UnitsDistance_KM;
  workout_data_fill_metric_value(WorkoutMetricType_AvgSpeed, text, sizeof(text), &data, &data);
  pbl_test_assert_str_eq("10.0", text);
  s_distance_units = UnitsDistance_Miles;
  workout_data_fill_metric_value(WorkoutMetricType_AvgSpeed, text, sizeof(text), &data, &data);
  pbl_test_assert_str_eq("6.2", text);
  data.duration_s = 0;
  pbl_test_assert_eq(0, workout_data_get_metric_value(WorkoutMetricType_AvgSpeed, &data));
  pbl_test_assert_eq(0, workout_data_get_metric_value(WorkoutMetricType_AvgCadence, &data));
  workout_data_fill_metric_value(WorkoutMetricType_AvgSpeed, text, sizeof(text), &data, &data);
  pbl_test_assert_str_eq("--", text);
  workout_data_fill_metric_value(WorkoutMetricType_AvgPace, text, sizeof(text), &data, &data);
  pbl_test_assert_str_eq("--", text);
  data.avg_pace = PBL_SEC_PER_HOUR;
  workout_data_fill_metric_value(WorkoutMetricType_AvgPace, text, sizeof(text), &data, &data);
  pbl_test_assert_str_eq("--", text);
  data.avg_pace = 314;
  workout_data_fill_metric_value(WorkoutMetricType_AvgPace, text, sizeof(text), &data, &data);
  pbl_test_assert_str_eq("5:14", text);
  data = (WorkoutData){.duration_s = 60};
  pbl_test_assert_eq(0, workout_data_get_metric_value(WorkoutMetricType_AvgSpeed, &data));
  pbl_test_assert_eq(0, workout_data_get_metric_value(WorkoutMetricType_AvgCadence, &data));
  data = (WorkoutData){.duration_s = 3600, .distance_m = 1000000, .steps = 180000};
  pbl_test_assert_eq(1000000, workout_data_get_metric_value(WorkoutMetricType_AvgSpeed, &data));
  pbl_test_assert_eq(3000, workout_data_get_metric_value(WorkoutMetricType_AvgCadence, &data));
}

PBL_TEST(workout_active, workout_render_cadence) {
  s_workout_data = (WorkoutData){
    .duration_s = 1800,
    .distance_m = 5000,
    .steps = 4500,
    .active_kcal = 320,
    .bpm = 148
  };
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_speed_and_calories) {
  s_distance_units = UnitsDistance_KM;
  s_workout_data = (WorkoutData){
    .duration_s = 1800,
    .distance_m = 5000,
    .steps = 4500,
    .active_kcal = 320,
    .bpm = 148,
    .avg_pace = 360
  };
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_zones) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .duration_s = 1800,
    .bpm = 152,
    .hr_zone_time_s = {312, 845, 503, 140},
  };
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 2);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_heart_page) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .duration_s = 1800,
    .distance_m = 5000,
    .steps = 4500,
    .bpm = 148,
    .avg_bpm = 142
  };
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 3);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_heart_page_low) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){
    .duration_s = 1800,
    .bpm = 62,
    .avg_bpm = 65,
  };
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 3);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

extern void prv_select_click_handler(ClickRecognizerRef recognizer, void *context);
extern void prv_down_click_handler(ClickRecognizerRef recognizer, void *context);

static void prv_double_press_select(WorkoutActiveWindow *window) {
  prv_select_click_handler(nullptr, window);
  prv_select_click_handler(nullptr, window);
}

PBL_TEST(workout_active, button_pause_cancel_resume_and_finish) {
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(4500, 1800, 5000, 148, HRZone_Zone1);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_double_press_select(window);
  pbl_test_assert(workout_service_is_paused());
  prv_down_click_handler(nullptr, window);
  pbl_test_assert(workout_service_is_workout_ongoing());
  prv_down_click_handler(nullptr, window);
  prv_select_click_handler(nullptr, window);
  pbl_test_assert(!workout_service_is_paused());
  prv_double_press_select(window);
  prv_down_click_handler(nullptr, window);
  prv_select_click_handler(nullptr, window);
  pbl_test_assert(!workout_service_is_workout_ongoing());
  pbl_test_assert_eq(s_workout_data.duration_s, 1800);
}

// Pausing takes two quick presses; a lone or slow press does not, and another button starts
// over. Resuming takes one.
PBL_TEST(workout_active, pause_needs_double_press) {
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(4500, 1800, 5000, 148, HRZone_Zone1);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  const uint64_t one_second = PBL_TICK_HZ;

  prv_select_click_handler(nullptr, window);
  pbl_test_assert(!workout_service_is_paused());
  fake_rtc_increment_ticks(one_second + 1);
  prv_select_click_handler(nullptr, window);
  pbl_test_assert(!workout_service_is_paused());

  prv_down_click_handler(nullptr, window);
  prv_select_click_handler(nullptr, window);
  pbl_test_assert(!workout_service_is_paused());

  fake_rtc_increment_ticks(one_second / 2);
  prv_select_click_handler(nullptr, window);
  pbl_test_assert(workout_service_is_paused());

  // Resuming takes one
  prv_select_click_handler(nullptr, window);
  pbl_test_assert(!workout_service_is_paused());
}

// Resuming from another client while "END WORKOUT?" shows must not turn the next select into
// a finish.
PBL_TEST(workout_active, external_resume_cancels_confirmation) {
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(4500, 1800, 5000, 148, HRZone_Zone1);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_double_press_select(window);
  prv_down_click_handler(nullptr, window);
  pbl_test_assert(workout_service_is_paused());
  workout_service_pause_workout(false);
  prv_update_timer_callback(window);
  prv_double_press_select(window);
  pbl_test_assert(workout_service_is_paused());
  pbl_test_assert(workout_service_is_workout_ongoing());
}

// A workout the service ended, e.g. abandoned or stopped by another client, finishes into its
// recap on the next tick instead of ticking on.
PBL_TEST(workout_active, service_stop_finishes_dashboard) {
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(4500, 1800, 5000, 148, HRZone_Zone1);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_update_timer_callback(window);
  pbl_test_assert_eq(s_workout_data.duration_s, 1800);
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(!workout_service_stop_workout());
  prv_update_timer_callback(window);
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(0, 0, 0, 0, HRZone_Zone0);
  prv_update_timer_callback(window);
  pbl_test_assert_eq(s_workout_data.duration_s, 1800);
}

extern bool prv_beat(WorkoutActiveWindow *window);
extern void prv_set_hr_plot(WorkoutActiveWindow *window, bool visible, bool animated);

// The heart beats once per new reading, only where it is drawn.
PBL_TEST(workout_active, heart_beats_on_new_readings) {
  if (!s_has_hrm) {
    return;
  }
  workout_service_start_workout(ActivitySessionType_Run);
  workout_service_set_current_workout_info(4500, 1800, 5000, 148, HRZone_Zone1);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  workout_service_set_hr_samples(1);
  workout_data_update(&s_workout_data);
  pbl_test_assert(prv_beat(window));
  pbl_test_assert(!prv_beat(window));
  workout_service_set_hr_samples(2);
  workout_data_update(&s_workout_data);
  pbl_test_assert(prv_beat(window));

  // The grid page has no heart.
  prv_cycle_scrollable_metrics(window);
  workout_service_set_hr_samples(3);
  workout_data_update(&s_workout_data);
  pbl_test_assert(!prv_beat(window));

  // The gauge does, unless the chart covers it.
  prv_cycle_scrollable_metrics(window);
  prv_cycle_scrollable_metrics(window);
  workout_service_set_hr_samples(4);
  workout_data_update(&s_workout_data);
  pbl_test_assert(prv_beat(window));
  prv_set_hr_plot(window, true, false);
  workout_service_set_hr_samples(5);
  workout_data_update(&s_workout_data);
  pbl_test_assert(!prv_beat(window));

  // Paused, no beat.
  prv_set_hr_plot(window, false, false);
  workout_service_pause_workout(true);
  workout_service_set_hr_samples(6);
  workout_data_update(&s_workout_data);
  pbl_test_assert(!prv_beat(window));
}

extern void prv_record_hr_sample(WorkoutActiveWindow *window);

PBL_TEST(workout_active, hr_history_rolls_after_one_minute) {
  WorkoutHrHistory history = {};
  for (int second = 0; second < 120; second++) {
    workout_hr_history_add(&history, second, 100 + second);
  }
  pbl_test_assert_eq(history.count, 60);
  for (int i = 0; i < 60; i++) {
    const WorkoutHrSample *sample = workout_hr_history_get(&history, i);
    pbl_test_assert_eq(sample->elapsed_s, i + 60);
    pbl_test_assert_eq(sample->bpm, i + 160);
  }
  pbl_test_assert_ptr_eq(workout_hr_history_get(&history, 60), nullptr);
}

PBL_TEST(workout_active, hr_history_duplicate_missing_and_reset) {
  WorkoutHrHistory history = {};
  workout_hr_history_add(&history, 10, 140);
  workout_hr_history_add(&history, 10, 142);
  pbl_test_assert_eq(history.count, 1);
  pbl_test_assert_eq(workout_hr_history_get(&history, 0)->bpm, 142);
  workout_hr_history_add(&history, 11, 0);
  workout_hr_history_add(&history, 15, 155);
  pbl_test_assert_eq(history.count, 3);
  pbl_test_assert_eq(workout_hr_history_get(&history, 1)->bpm, 0);
  pbl_test_assert_eq(workout_hr_history_get(&history, 2)->elapsed_s, 15);
  workout_hr_history_add(&history, 0, 130);
  pbl_test_assert_eq(history.count, 1);
  pbl_test_assert_eq(workout_hr_history_get(&history, 0)->elapsed_s, 0);
}

PBL_TEST(workout_active, hr_history_autoscale) {
  WorkoutHrHistory history = {};
  int minimum;
  int maximum;
  pbl_test_assert(!workout_hr_history_range(&history, 0, &minimum, &maximum));
  workout_hr_history_add(&history, 0, 200);
  workout_hr_history_add(&history, 1, 132);
  workout_hr_history_add(&history, 59, 157);
  workout_hr_history_add(&history, 60, 0);
  workout_hr_history_add(&history, 61, 190);
  pbl_test_assert(workout_hr_history_range(&history, 60, &minimum, &maximum));
  pbl_test_assert_eq(minimum, 130);
  pbl_test_assert_eq(maximum, 160);
  pbl_test_assert(!workout_hr_history_range(&history, 121, &minimum, &maximum));
  workout_hr_history_add(&history, 122, 140);
  pbl_test_assert(workout_hr_history_range(&history, 122, &minimum, &maximum));
  pbl_test_assert_eq(minimum, 130);
  pbl_test_assert_eq(maximum, 150);
}

static void prv_render_history(WorkoutActiveWindow *window) {
  for (int i = 0; i < 3; i++) {
    prv_cycle_scrollable_metrics(window);
  }
  prv_set_hr_plot(window, true, false);
  prv_create_window_and_render(window, 0);
}

PBL_TEST(workout_active, workout_render_heart_plot) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){.avg_bpm = 145};
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  for (int second = 1; second <= 90; second++) {
    s_workout_data.duration_s = second;
    s_workout_data.bpm = second >= 65 && second <= 70 ? 0 : 120 + second % 60;
    prv_record_hr_sample(window);
  }
  prv_render_history(window);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, workout_render_heart_plot_no_data) {
  if (!s_has_hrm) {
    return;
  }
  s_workout_data = (WorkoutData){.duration_s = 60};
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_render_history(window);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(workout_active, left_hand_workout_render_paused) {
  display_orientation_set_left(true);
  s_workout_data = (WorkoutData){.duration_s = 754, .distance_m = 2400, .avg_pace = 314};
  workout_service_pause_workout(true);
  WorkoutActiveWindow *window = workout_active_create_for_activity_type(
      ActivitySessionType_Run, &s_workout_data, &s_workout_controller);
  prv_create_window_and_render(window, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
