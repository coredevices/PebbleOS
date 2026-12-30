/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/work.h>
#include <pbl/util/units.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/core/event_loop.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_calculators.h>
#include <pebble/services/activity/workout_service.h>
#include <pebble/services/hrm/hrm_activity_scene.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/time.h>
#include <pebble/syscalls.h>

// ---------------------------------------------------------------------------------------
#include <fake_mutex.h>
#include <fake_rtc.h>

extern void prv_abandon_workout_timer_callback(void *data);
extern void prv_abandoned_notification_timer_callback(void *data);
extern void prv_workout_timer_cb(struct pbl_work *work);
extern bool workout_service_get_avg_hr(int32_t *avg_hr_out);
extern bool workout_service_get_current_workout_hr_zone_time(int32_t *hr_zone_time_s_out);
extern void workout_service_get_active_kcalories(int32_t *active);
extern void workout_service_reset(void);

// Stubs
///////////////////////////////////////////////////////////

static ActivitySession s_saved_session;
void activity_sessions_prv_add_activity_session(ActivitySession *session) {
  s_saved_session = *session;
}
void activity_sessions_prv_delete_activity_session(ActivitySession *session) {
}
void activity_algorithm_enable_activity_tracking(bool enable) {
}

bool activity_get_sessions(uint32_t *session_entries, ActivitySession *sessions) {
  return false;
}

uint8_t activity_prefs_get_age_years(void) {
  return 30; // This is our current default
}

ActivityGender activity_prefs_get_gender(void) {
  return ActivityGenderMale;
}

uint16_t activity_prefs_get_weight_dag(void) {
  return 7539;
}

uint16_t activity_prefs_get_height_mm(void) {
  return 1900;
}

uint8_t activity_prefs_heart_get_elevated_hr(void) {
  return 100;
}

uint8_t activity_prefs_heart_get_zone1_threshold(void) {
  return 130;
}

uint8_t activity_prefs_heart_get_zone2_threshold(void) {
  return 154;
}

uint8_t activity_prefs_heart_get_zone3_threshold(void) {
  return 172;
}

static HRMonitoringInterval s_hrm_measurement_interval;
HRMonitoringInterval activity_prefs_get_hrm_measurement_interval(void) {
  return s_hrm_measurement_interval;
}

AppInstallId app_get_app_id(void) {
  return 0;
}

// ---------------------------------------------------------------------------------------

static bool s_hrm_subscribed;
static uint32_t s_hrm_expiration;
static HRMFeature s_hrm_features;
HRMSessionRef sys_hrm_manager_app_subscribe(AppInstallId app_id, uint32_t update_interval_s,
                                            uint16_t expire_s, HRMFeature features) {
  s_hrm_subscribed = true;
  s_hrm_expiration = expire_s;
  s_hrm_features = features;
  return 1;
}

bool sys_hrm_manager_unsubscribe(HRMSessionRef ref) {
  if (!s_hrm_subscribed || ref == HRM_INVALID_SESSION_REF) {
    return false;
  }
  s_hrm_subscribed = false;
  s_hrm_expiration = 0;
  return true;
}

bool sys_hrm_manager_set_update_interval(HRMSessionRef session, uint32_t update_interval_s,
                                         uint16_t expire_s) {
  if (!s_hrm_subscribed || session == HRM_INVALID_SESSION_REF) {
    return false;
  }
  s_hrm_expiration = expire_s;
  return true;
}

void hrm_manager_set_activity_scene(HRMActivityScene scene) {
  (void)scene;
}

bool sys_hrm_manager_set_features(HRMSessionRef session, HRMFeature features) {
  (void)session;
  s_hrm_features = features;
  return true;
}

uint32_t time_get_uptime_seconds(void) {
  return PBL_SEC_PER_DAY + pbl_realtime();
}

static uint32_t s_total_step_count;
bool activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  if (metric != ActivityMetricStepCount) {
    return false;
  }
  *history = s_total_step_count;
  return true;
}

FAKE_VOID_FUNC(workout_utils_send_abandoned_workout_notification);

// The app opening and closing reaches Main later; the tests drive its timers directly
void main_work_call(pbl_work_call_fn_t callback, void *data) {
}

// ---------------------------------------------------------------------------------------
static void prv_inc_steps_and_put_event(int steps) {
  s_total_step_count += steps;

  const struct health_event event = {
    .type = HealthEventMovementUpdate,
    .data.movement_update.steps = s_total_step_count,
  };

  workout_service_health_event_handler(&event);
}

// ---------------------------------------------------------------------------------------
// Algorithm confidence values used by the tests
#define CONF_HIGH (90)
#define CONF_LOW  (75)
#define CONF_POOR (40)

static void prv_put_hr_event(int bpm, bool off_wrist, uint8_t confidence) {
  const struct health_event event = {
    .type = HealthEventHeartRateUpdate,
    .data.heart_rate_update.current_bpm = bpm,
    .data.heart_rate_update.off_wrist = off_wrist,
    .data.heart_rate_update.confidence = confidence,
  };

  workout_service_health_event_handler(&event);
}

static void prv_put_bpm_event(int bpm, uint8_t confidence) {
  prv_put_hr_event(bpm, false /*off_wrist*/, confidence);
}

static void prv_put_offwrist_event(void) {
  prv_put_hr_event(0, true /*off_wrist*/, 0);
}

static void prv_inc_time(int seconds) {
  fake_rtc_increment_time(seconds);
  prv_workout_timer_cb(nullptr);
}

static void prv_assert_current_hr(int expected_bpm, HRZone expected_zone) {
  int32_t bpm;
  HRZone hr_zone;
  pbl_test_assert(
      workout_service_get_current_workout_info(nullptr, nullptr, nullptr, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, expected_bpm);
  pbl_test_assert_eq(hr_zone, expected_zone);
}

// ---------------------------------------------------------------------------------------
PBL_TEST_SETUP(workout_service) {
  fake_rtc_init(0, 0);

  workout_service_reset();

  // Start the step value for the day at X
  s_total_step_count = 5000;
  s_hrm_expiration = 0;
  s_hrm_subscribed = false;
  s_hrm_features = HRMFeature_BPM;
  s_hrm_measurement_interval = HRMonitoringInterval_10Min;
  RESET_FAKE(workout_utils_send_abandoned_workout_notification);

  const bool assert_all_unlocked = true;
  fake_mutex_reset(assert_all_unlocked);
  workout_service_init();
}

PBL_TEST_TEARDOWN(workout_service) {
  workout_service_stop_workout();

  const bool assert_all_unlocked = true;
  fake_mutex_reset(assert_all_unlocked);
}

// ---------------------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, basic) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  int32_t steps, duration_s, distance_m, bpm;
  HRZone hr_zone;

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 0);
  pbl_test_assert_eq(duration_s, 0);
  pbl_test_assert_eq(distance_m, 0);
  pbl_test_assert_eq(bpm, 0);
  pbl_test_assert_eq(hr_zone, 0);

  // Get some step info
  prv_inc_time(5 * PBL_SEC_PER_MIN);
  prv_inc_steps_and_put_event(900 /* 180 steps per min * 5 mins */);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 900);
  pbl_test_assert_eq(5900, s_total_step_count);
  pbl_test_assert_eq(distance_m, 1201 /* 1.2km in 5 mins is reasonable */);
  pbl_test_assert_eq(duration_s, 5 * PBL_SEC_PER_MIN);

  // Get some HR info
  prv_put_bpm_event(100, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 100);
  pbl_test_assert_eq(hr_zone, 0);

  // Get some more step info
  prv_inc_time(5 * PBL_SEC_PER_MIN);
  prv_inc_steps_and_put_event(900 /* 180 steps per min * 5 mins */);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 1800);
  pbl_test_assert_eq(6800, s_total_step_count);
  pbl_test_assert_eq(distance_m, 2402 /* 2.4km in 10 mins is reasonable */);
  pbl_test_assert_eq(duration_s, 10 * PBL_SEC_PER_MIN);

  // Get some more HR info
  prv_inc_time(10);
  prv_put_bpm_event(180, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 180);
  pbl_test_assert_eq(hr_zone, 3);
  pbl_test_assert_eq(duration_s, 10 * PBL_SEC_PER_MIN + 10);

  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(
      !workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, takeover_activity_session) {
  int32_t steps, duration_s, distance_m, bpm, active_kcalories;
  HRZone hr_zone;

  // We have a session that started at utc=10 and length_min of 10. Increment the time
  // so that makes sense
  prv_inc_time(610);

  // Start a new session
  ActivitySession session = {
    .start_utc = 10,
    .length_min = 10,
    .type = ActivitySessionType_Run,
    .ongoing = true,
    .manual = false,
    .step_data = {
      .steps = 2000,
      .active_kcalories = 200,
      .resting_kcalories = 100,
      .distance_meters = 1600,
    },
  };

  pbl_test_assert(workout_service_takeover_activity_session(&session));

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 2000);
  pbl_test_assert_eq(duration_s, 600);
  pbl_test_assert_eq(distance_m, 1600);

  // Get the active calories, should be same as session
  workout_service_get_active_kcalories(&active_kcalories);
  pbl_test_assert_eq(200, active_kcalories);

  // Add some time and steps
  prv_inc_time(600); /* 10 mins */
  prv_inc_steps_and_put_event(1800 /* 180 steps per min * 10 mins */);

  // Grab the new distance and active_kcalories
  int32_t new_active_kcalories, new_distance_m;
  pbl_test_assert(workout_service_get_current_workout_info(&steps, &duration_s, &new_distance_m,
                                                           &bpm, &hr_zone));

  // Compute our own version of active_kcalories
  const int32_t distance_delta_m = (new_distance_m - distance_m);
  const int32_t calculated_active_kcalories =
      PBL_DIV_ROUND_CLOSEST(activity_private_compute_active_calories(
                                distance_delta_m * PBL_MM_PER_M, 600 * PBL_MSEC_PER_SEC),
                            ACTIVITY_CALORIES_PER_KCAL);

  // Make sure that the new_active_kcalories has increased
  workout_service_get_active_kcalories(&new_active_kcalories);
  pbl_test_assert(active_kcalories < new_active_kcalories);

  // Double check that we calculated the same value that the workout service got
  pbl_test_assert_eq(calculated_active_kcalories, new_active_kcalories - active_kcalories);

  workout_service_stop_workout();

  // Pull out the saved session and make sure it matches our numbers
  ActivitySession *stored_session = &s_saved_session;
  pbl_test_assert_eq(stored_session->start_utc, session.start_utc);
  pbl_test_assert_eq(stored_session->length_min, 20);
  pbl_test_assert_eq(stored_session->step_data.steps, 3800);
  pbl_test_assert_eq(stored_session->step_data.active_kcalories, 200 + calculated_active_kcalories);
  pbl_test_assert_eq(
      stored_session->step_data.resting_kcalories,
      PBL_DIV_ROUND_CLOSEST(activity_private_compute_resting_calories(stored_session->length_min),
                            ACTIVITY_CALORIES_PER_KCAL));
  pbl_test_assert(stored_session->manual);
  pbl_test_assert(stored_session->step_data.distance_meters > 2000);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, pause_resume) {
  int32_t steps, duration_s, distance_m, bpm;
  HRZone hr_zone;

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(10);
  prv_inc_steps_and_put_event(10);
  prv_put_bpm_event(100, CONF_HIGH);

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 10);
  pbl_test_assert_eq(duration_s, 10);
  pbl_test_assert_eq(bpm, 100);

  pbl_test_assert(workout_service_pause_workout(true));

  // Get some new data but out stats shouldn't change (except HR)
  prv_inc_time(10);
  prv_inc_steps_and_put_event(10);
  prv_put_bpm_event(110, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 10);
  pbl_test_assert_eq(duration_s, 10);
  pbl_test_assert_eq(bpm, 110);

  // Get some more new data and out stats still shouldn't change (except HR)
  prv_inc_time(10);
  prv_inc_steps_and_put_event(10);
  prv_put_bpm_event(190, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 10);
  pbl_test_assert_eq(duration_s, 10);
  pbl_test_assert_eq(bpm, 190);

  // Resume the workout and get more data (it updates this time)
  pbl_test_assert(workout_service_pause_workout(false));
  prv_inc_time(10);
  prv_inc_steps_and_put_event(10);
  prv_put_bpm_event(80, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 20);
  pbl_test_assert_eq(duration_s, 20);
  pbl_test_assert_eq(bpm, 80);

  pbl_test_assert(workout_service_pause_workout(true));
  pbl_test_assert(workout_service_pause_workout(true));
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 20);
  pbl_test_assert_eq(duration_s, 20);
  pbl_test_assert_eq(bpm, 80);

  prv_inc_time(10);
  prv_inc_steps_and_put_event(10);
  prv_put_bpm_event(117, CONF_HIGH);

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 20);
  pbl_test_assert_eq(duration_s, 20);
  pbl_test_assert_eq(bpm, 117);

  pbl_test_assert(workout_service_pause_workout(false));
  pbl_test_assert(workout_service_pause_workout(false));

  prv_inc_time(10);
  prv_inc_steps_and_put_event(10);
  prv_put_bpm_event(113, CONF_HIGH);

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 30);
  pbl_test_assert_eq(duration_s, 30);
  pbl_test_assert_eq(bpm, 113);

  pbl_test_assert(workout_service_stop_workout());
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, expire_hr_reading) {
  int32_t steps, duration_s, distance_m, bpm;
  HRZone hr_zone;

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_put_bpm_event(100, CONF_HIGH);

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 100);

  // Time forward X seconds
  prv_inc_time(30);

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 100);

  // Time forward X seconds
  prv_inc_time(30);

  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  // HR Reading has expired. Should return 0
  pbl_test_assert_eq(bpm, 0);

  pbl_test_assert(workout_service_stop_workout());
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, receive_offwrist_reading) {
  int32_t steps, duration_s, distance_m, bpm;
  HRZone hr_zone;

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  // Put a good quality reading. Verify it was accepted.
  prv_put_bpm_event(100, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 100);

  // Put an OffWrist reading. Verify we received it.
  prv_put_offwrist_event();
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 0);
  pbl_test_assert_eq(hr_zone, HRZone_Zone0);

  // Put a good quality reading. Verify it was accepted.
  prv_put_bpm_event(100, CONF_HIGH);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(bpm, 100);

  pbl_test_assert(workout_service_stop_workout());
}

// ---------------------------------------------------------------------------------------
// Confidence often stays below HRM_CONFIDENCE_HIGH for a whole run; the display must keep up.
PBL_TEST(workout_service, low_confidence_hr_is_used) {
  int32_t avg_hr;
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  prv_put_bpm_event(120, CONF_LOW);
  prv_assert_current_hr(120, HRZone_Zone0);
  prv_put_bpm_event(150, CONF_LOW);
  prv_assert_current_hr(150, HRZone_Zone1);
  prv_put_bpm_event(160, CONF_LOW);
  prv_assert_current_hr(150, HRZone_Zone1);
  prv_put_bpm_event(170, CONF_LOW);
  prv_assert_current_hr(160, HRZone_Zone2);

  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 150);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, low_confidence_hr_extends_expiry) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_put_bpm_event(168, CONF_HIGH);

  for (int i = 0; i < 4; i++) {
    prv_inc_time(15);
    prv_put_bpm_event(166, CONF_POOR);
    prv_assert_current_hr(166, HRZone_Zone2);
  }
  prv_inc_time(59);
  prv_assert_current_hr(166, HRZone_Zone2);

  prv_inc_time(1);
  prv_assert_current_hr(0, HRZone_Zone0);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, low_confidence_hr_median_and_high_recovery) {
  int32_t avg_hr;
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  prv_put_bpm_event(160, CONF_LOW);
  prv_assert_current_hr(160, HRZone_Zone2);
  prv_put_bpm_event(180, CONF_LOW);
  prv_assert_current_hr(180, HRZone_Zone3);
  prv_put_bpm_event(100, CONF_POOR);
  prv_assert_current_hr(160, HRZone_Zone2);
  prv_put_bpm_event(170, CONF_LOW);
  prv_assert_current_hr(170, HRZone_Zone2);
  prv_put_bpm_event(150, CONF_LOW);
  prv_assert_current_hr(150, HRZone_Zone1);
  prv_put_bpm_event(140, CONF_LOW);
  prv_assert_current_hr(150, HRZone_Zone1);

  // The average uses raw samples, rather than the displayed medians.
  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 150);

  prv_put_bpm_event(200, CONF_HIGH);
  prv_assert_current_hr(200, HRZone_Zone3);
  prv_put_bpm_event(130, CONF_LOW);
  prv_assert_current_hr(130, HRZone_Zone1);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, hr_resets_clear_median) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_put_bpm_event(140, CONF_LOW);
  prv_put_bpm_event(160, CONF_LOW);
  prv_put_bpm_event(150, CONF_LOW);
  prv_assert_current_hr(150, HRZone_Zone1);

  prv_put_offwrist_event();
  prv_assert_current_hr(0, HRZone_Zone0);
  prv_put_bpm_event(100, CONF_LOW);
  prv_assert_current_hr(100, HRZone_Zone0);
  prv_put_bpm_event(120, CONF_LOW);
  prv_assert_current_hr(120, HRZone_Zone0);

  prv_inc_time(60);
  prv_assert_current_hr(0, HRZone_Zone0);
  prv_put_bpm_event(80, CONF_LOW);
  prv_assert_current_hr(80, HRZone_Zone0);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, hr_confidence_and_paused_statistics) {
  int32_t avg_hr;
  int32_t hr_zone_time_s[HRZoneCount];
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_put_bpm_event(140, CONF_HIGH);
  prv_inc_time(10);
  prv_put_bpm_event(140, CONF_HIGH);

  pbl_test_assert(workout_service_pause_workout(true));
  prv_inc_time(10);
  prv_put_bpm_event(160, CONF_LOW);
  prv_assert_current_hr(160, HRZone_Zone2);
  prv_put_bpm_event(100, CONF_POOR);
  prv_put_bpm_event(180, CONF_POOR);
  prv_assert_current_hr(160, HRZone_Zone2);
  prv_inc_time(10);
  prv_put_bpm_event(180, CONF_HIGH);
  prv_assert_current_hr(180, HRZone_Zone3);

  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 140);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 0);

  pbl_test_assert(workout_service_pause_workout(false));
  prv_inc_time(10);
  prv_put_bpm_event(160, CONF_LOW);
  prv_put_bpm_event(100, CONF_POOR);
  prv_put_bpm_event(200, CONF_POOR);
  prv_assert_current_hr(160, HRZone_Zone2);
  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 148);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 0);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, working_out_past_midnight) {
  int32_t steps, duration_s, distance_m, bpm;
  HRZone hr_zone;

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  // Start with only 10 steps and make sure it updates.
  prv_inc_steps_and_put_event(10);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 10);

  // Increment a lot so we can make sure that the wrap around of midnight works.
  prv_inc_steps_and_put_event(1000);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 1010);

  // Pretend we wrap around midnight. Midnight will reset the step count.
  s_total_step_count = 0;

  // Put some steps and make sure we don't delete or freak out, and append the new step count.
  prv_inc_steps_and_put_event(50);
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &hr_zone));
  pbl_test_assert_eq(steps, 1060);
}

// ---------------------------------------------------------------------------------------
// Open the app and close the app. Make sure the HR monitor turns off instantly
PBL_TEST(workout_service, app_open_close_no_workout) {
  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app, confirm that we are now subscribed with no end in sight
  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  workout_service_frontend_closed();
  pbl_test_assert(!s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// Open the app, start a workout, close the app. Make sure the HR stays on for
// WORKOUT_ACTIVE_HR_SUBSCRIPTION_TS_EXPIRE
PBL_TEST(workout_service, app_open_close_active_workout) {
  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app, confirm that we are now subscribed with no end in sight
  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  workout_service_frontend_closed();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, PBL_SEC_PER_HOUR);
}

// ---------------------------------------------------------------------------------------
// Open the app, start a workout, 30s, stop the workout. Make sure the HR turns off instantly
// since workout wasn't valid (too short)
PBL_TEST(workout_service, app_open_close_ended_invalid_workout) {
  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app, confirm that we are now subscribed with no end in sight
  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  prv_inc_time(1 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  // Workout of 30 seconds duration. Should be invalid, not keep HR on after leaving
  prv_inc_time(30);
  pbl_test_assert(workout_service_stop_workout());

  workout_service_frontend_closed();
  pbl_test_assert(!s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// Open the app, start a workout, 120s, stop the workout, 120s, close app.
// Make sure the HR stays on for WORKOUT_ENDED_HR_SUBSCRIPTION_TS_EXPIRE - 120s
PBL_TEST(workout_service, app_open_close_valid_workout) {
  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app, confirm that we are now subscribed with no end in sight
  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  prv_inc_time(1 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  // Workout of 120 seconds duration. Should be valid
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());

  prv_inc_time(2 * PBL_SEC_PER_MIN);

  workout_service_frontend_closed();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 8 * PBL_SEC_PER_MIN);
}

// ---------------------------------------------------------------------------------------
// Same as above, but with background HR monitoring disabled. The user expects the sensor to run
// only during an activity, so closing the app after a workout must turn it off immediately rather
// than running the post-workout recovery window.
PBL_TEST(workout_service, app_open_close_valid_workout_hrm_disabled) {
  s_hrm_measurement_interval = HRMonitoringInterval_Disabled;

  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app, confirm that we are now subscribed with no end in sight
  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  prv_inc_time(1 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  // Workout of 120 seconds duration. Should be valid
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());

  prv_inc_time(2 * PBL_SEC_PER_MIN);

  workout_service_frontend_closed();
  pbl_test_assert(!s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// With background HR monitoring disabled, closing the app while a workout is still running must
// still keep the sensor on -- an ongoing workout is exactly the "during an activity" case.
PBL_TEST(workout_service, app_open_close_active_workout_hrm_disabled) {
  s_hrm_measurement_interval = HRMonitoringInterval_Disabled;

  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  workout_service_frontend_closed();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, PBL_SEC_PER_HOUR);
}

// ---------------------------------------------------------------------------------------
// Open the app, start a workout, 120s, stop the workout, 20 min, close app.
// Make sure the HR turns off right after we leave the app.
PBL_TEST(workout_service, app_open_wait_close_valid_workout) {
  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app, confirm that we are now subscribed with no end in sight
  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  prv_inc_time(1 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  // Workout of 120 seconds duration. Should be valid
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());

  // Wait 20 minutes. By this time, as soon as we leave the app, we should turn off the HR device.
  prv_inc_time(20 * PBL_SEC_PER_MIN);

  workout_service_frontend_closed();
  pbl_test_assert(!s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// Stopping a workout should immediately apply a recovery-window expiration to the active HR
// subscription so sampling drops back to the user's preferred rate within a bounded time, even
// if the user lingers on the summary screen or the app exit path is otherwise delayed.
PBL_TEST(workout_service, stop_workout_starts_recovery_timer) {
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());

  // The 1-second subscription should now have a 10-minute expiration so it doesn't run forever.
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 10 * PBL_SEC_PER_MIN);
}

// ---------------------------------------------------------------------------------------
// Starting another workout in the same app session before the 10-minute recovery window
// expires must clear the expiration so HR stays on for the whole new workout.
PBL_TEST(workout_service, back_to_back_workout_clears_recovery_expiration) {
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  workout_service_frontend_opened();
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 10 * PBL_SEC_PER_MIN);

  prv_inc_time(20);
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Open));
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// Starting another workout in the same app session after the 10-minute recovery window has
// already expired and freed the HRM session must re-subscribe cleanly.
PBL_TEST(workout_service, back_to_back_workout_resubscribes_after_recovery_expires) {
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  workout_service_frontend_opened();
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 10 * PBL_SEC_PER_MIN);

  // Simulate hrm_manager expiring and removing the session after 10 minutes.
  prv_inc_time(11 * PBL_SEC_PER_MIN);
  s_hrm_subscribed = false;
  s_hrm_expiration = 0;

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Open));
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// With background HR monitoring disabled, stopping a workout must unsubscribe immediately
// rather than keeping the sensor on for a recovery window; starting another re-subscribes.
PBL_TEST(workout_service, stop_workout_unsubscribes_when_hrm_disabled) {
  s_hrm_measurement_interval = HRMonitoringInterval_Disabled;
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  workout_service_frontend_opened();
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(!s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Open));
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
// Stopping an invalid (< 1 min) workout must unsubscribe immediately rather than starting
// a 10-minute recovery window; starting another workout in the same app session re-subscribes.
PBL_TEST(workout_service, stop_invalid_workout_unsubscribes) {
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  workout_service_frontend_opened();
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(30);
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(!s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Open));
  pbl_test_assert(s_hrm_subscribed);
  pbl_test_assert_eq(s_hrm_expiration, 0);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, heart_rate_zone_time) {
  const int ZONE_0_HR = 100;
  const int ZONE_1_HR = 140;
  const int ZONE_2_HR = 160;
  const int ZONE_3_HR = 180;

  int32_t hr_zone_time_s[HRZoneCount];

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 0);

  prv_put_bpm_event(ZONE_1_HR, CONF_HIGH);
  prv_inc_time(10);
  prv_put_bpm_event(ZONE_1_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 0);

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_2_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 0);

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_3_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 0);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 10);

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_0_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 10);

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_1_HR, CONF_HIGH);
  workout_service_get_current_workout_hr_zone_time(hr_zone_time_s);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 20);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 10);

  // Pause the workout. Don't accumulate time in zones
  pbl_test_assert(workout_service_pause_workout(true));

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_3_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 20);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 10);

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_1_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 20);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 10);

  // Unpause workout
  pbl_test_assert(workout_service_pause_workout(false));
  prv_inc_time(10);
  prv_put_bpm_event(ZONE_3_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 20);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 20);

  prv_inc_time(10);
  prv_put_bpm_event(ZONE_2_HR, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone0], 10);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone1], 20);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone2], 20);
  pbl_test_assert_eq(hr_zone_time_s[HRZone_Zone3], 20);

  pbl_test_assert(!workout_service_get_current_workout_hr_zone_time(nullptr));
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(!workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, avg_hr) {
  int32_t avg_hr;
  pbl_test_assert(!workout_service_get_avg_hr(&avg_hr));

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));

  prv_put_bpm_event(140, CONF_HIGH);
  prv_put_bpm_event(140, CONF_HIGH);
  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 140);

  prv_put_bpm_event(160, CONF_HIGH);
  prv_put_bpm_event(160, CONF_HIGH);
  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 150);

  pbl_test_assert(workout_service_pause_workout(true));

  prv_put_bpm_event(200, CONF_HIGH);
  prv_put_bpm_event(200, CONF_HIGH);
  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 150);

  pbl_test_assert(workout_service_pause_workout(false));

  prv_put_bpm_event(180, CONF_HIGH);
  prv_put_bpm_event(180, CONF_HIGH);
  pbl_test_assert(workout_service_get_avg_hr(&avg_hr));
  pbl_test_assert_eq(avg_hr, 160);
}

// ---------------------------------------------------------------------------------------
// Open the app, start a workout, close app.
// 55 min - Make sure the notification was sent.
// 60 min - Make sure the workout was ended.
PBL_TEST(workout_service, abandon_workout) {
  // Put some time into the clock
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Open the app and wait a minute
  workout_service_frontend_opened();
  prv_inc_time(1 * PBL_SEC_PER_MIN);

  // Start workout and workout for 5 minutes
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(5 * PBL_SEC_PER_MIN);

  // Close app and wait 30 minutes
  workout_service_frontend_closed();
  prv_inc_time(30 * PBL_SEC_PER_MIN);

  // Make sure notification is not sent yet and the workout is still ongoing
  pbl_test_assert_eq(workout_utils_send_abandoned_workout_notification_fake.call_count, 0);
  pbl_test_assert(workout_service_is_workout_ongoing());

  // Wait 25 minutes, call evented timer callback and make sure the notification is sent
  prv_inc_time(25 * PBL_SEC_PER_MIN);
  prv_abandoned_notification_timer_callback(nullptr);
  pbl_test_assert_eq(workout_utils_send_abandoned_workout_notification_fake.call_count, 1);

  // Wait 5 minutes, call evented timer callback and make sure the workout was ended
  prv_inc_time(5 * PBL_SEC_PER_MIN);
  prv_abandon_workout_timer_callback(nullptr);
  pbl_test_assert(!workout_service_is_workout_ongoing());
}

PBL_TEST(workout_service, metrics) {
  WorkoutServiceMetrics metrics = {.steps = 123};
  pbl_test_assert(!workout_service_get_current_workout_metrics(&metrics));
  pbl_test_assert_eq(123, metrics.steps);
  pbl_test_assert(!workout_service_get_current_workout_metrics(nullptr));

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_inc_time(60);
  prv_put_bpm_event(140, CONF_HIGH);
  prv_put_bpm_event(140, CONF_HIGH);
  prv_put_bpm_event(160, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  pbl_test_assert_eq(160, metrics.current_bpm);
  pbl_test_assert_eq(3, metrics.hr_samples);
  pbl_test_assert_eq(147, metrics.avg_bpm);

  int32_t steps, duration_s, distance_m, bpm;
  HRZone zone;
  int32_t kcal;
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &zone));
  workout_service_get_active_kcalories(&kcal);
  pbl_test_assert_eq(steps, metrics.steps);
  pbl_test_assert_eq(duration_s, metrics.duration_s);
  pbl_test_assert_eq(distance_m, metrics.distance_m);
  pbl_test_assert_eq(zone, metrics.current_hr_zone);
  pbl_test_assert_eq(kcal, metrics.active_kcal);
  int32_t hr_zone_time_s[HRZoneCount];
  pbl_test_assert(workout_service_get_current_workout_hr_zone_time(hr_zone_time_s));
  pbl_test_assert_mem_eq(hr_zone_time_s, metrics.hr_zone_time_s, sizeof(hr_zone_time_s));

  pbl_test_assert(workout_service_pause_workout(true));
  prv_put_bpm_event(150, CONF_HIGH);
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  pbl_test_assert_eq(3, metrics.hr_samples);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, hr_active_calories) {
  const uint32_t ten_s_cal = activity_private_compute_active_calories_from_hr(140, 10000);
  int32_t kcal;

  // An open workout with no steps still burns calories from heart rate
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Open));
  prv_put_bpm_event(140, CONF_HIGH);
  for (int i = 0; i < 60; i++) {
    prv_inc_time(10);
    prv_put_bpm_event(140, CONF_HIGH);
  }
  workout_service_get_active_kcalories(&kcal);
  pbl_test_assert_eq(PBL_DIV_ROUND_CLOSEST(60 * ten_s_cal, ACTIVITY_CALORIES_PER_KCAL), kcal);

  // Time while paused isn't counted
  pbl_test_assert(workout_service_pause_workout(true));
  prv_inc_time(10);
  prv_put_bpm_event(140, CONF_HIGH);
  pbl_test_assert(workout_service_pause_workout(false));
  int32_t paused_kcal;
  workout_service_get_active_kcalories(&paused_kcal);
  pbl_test_assert_eq(kcal, paused_kcal);

  // A gap after going off-wrist isn't credited
  prv_put_offwrist_event();
  prv_inc_time(5 * PBL_SEC_PER_MIN);
  prv_put_bpm_event(140, CONF_HIGH);
  int32_t gap_kcal;
  workout_service_get_active_kcalories(&gap_kcal);
  pbl_test_assert_eq(kcal, gap_kcal);

  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert_eq(s_saved_session.step_data.active_kcalories, kcal);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, step_calories_win_when_higher) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Run));
  prv_put_bpm_event(70, CONF_HIGH);
  prv_inc_time(5 * PBL_SEC_PER_MIN);
  prv_put_bpm_event(70, CONF_HIGH);
  prv_inc_steps_and_put_event(900 /* 180 steps per min * 5 mins */);

  // A resting heart rate gives no active calories, so the distance estimate is reported
  int32_t steps, duration_s, distance_m, bpm;
  HRZone zone;
  pbl_test_assert(
      workout_service_get_current_workout_info(&steps, &duration_s, &distance_m, &bpm, &zone));
  const int32_t step_kcal =
      PBL_DIV_ROUND_CLOSEST(activity_private_compute_active_calories(
                                distance_m * PBL_MM_PER_M, 5 * PBL_SEC_PER_MIN * PBL_MSEC_PER_SEC),
                            ACTIVITY_CALORIES_PER_KCAL);
  int32_t kcal;
  workout_service_get_active_kcalories(&kcal);
  pbl_test_assert_gt(step_kcal, 0);
  pbl_test_assert_eq(step_kcal, kcal);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, supported_types) {
  pbl_test_assert(!workout_service_is_workout_type_supported(ActivitySessionType_None));
  pbl_test_assert(!workout_service_is_workout_type_supported(ActivitySessionType_RestfulNap));
  pbl_test_assert(!workout_service_is_workout_type_supported(ActivitySessionTypeCount));
  for (int type = ActivitySessionType_Walk; type < ActivitySessionTypeCount; type++) {
    pbl_test_assert(workout_service_is_workout_type_supported(type));
    pbl_test_assert(workout_service_start_workout(type));
    pbl_test_assert(workout_service_stop_workout());
  }
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, stepless_workout_has_no_distance) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Cycling));
  prv_inc_time(30 * PBL_SEC_PER_MIN);
  prv_inc_steps_and_put_event(900);

  // Without a heart rate the calories are those of the typical intensity
  WorkoutServiceMetrics metrics;
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  const int32_t expected = PBL_DIV_ROUND_CLOSEST(activity_private_compute_active_calories_from_met(
                                                     70, 30 * PBL_SEC_PER_MIN * PBL_MSEC_PER_SEC),
                                                 ACTIVITY_CALORIES_PER_KCAL);
  pbl_test_assert_gt(expected, 0);
  pbl_test_assert_eq(900, metrics.steps);
  pbl_test_assert_eq(0, metrics.distance_m);
  pbl_test_assert_eq(expected, metrics.active_kcal);

  // Pausing stops them
  pbl_test_assert(workout_service_pause_workout(true));
  prv_inc_time(10 * PBL_SEC_PER_MIN);
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  pbl_test_assert_eq(expected, metrics.active_kcal);

  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert_eq(ActivitySessionType_Cycling, s_saved_session.type);
  pbl_test_assert_eq(0, s_saved_session.step_data.distance_meters);
  pbl_test_assert_eq(expected, s_saved_session.step_data.active_kcalories);
}

// ---------------------------------------------------------------------------------------
static bool s_touch_locked;

void touch_service_set_locked(bool locked) {
  s_touch_locked = locked;
}

PBL_TEST(workout_service, swimming_locks_touch) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Cycling));
  pbl_test_assert(!s_touch_locked);
  pbl_test_assert(workout_service_stop_workout());

  // From start to stop, paused or not
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Swimming));
  pbl_test_assert(s_touch_locked);
  pbl_test_assert(workout_service_pause_workout(true));
  pbl_test_assert(s_touch_locked);
  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert(!s_touch_locked);
}

// ---------------------------------------------------------------------------------------
static void prv_swim_strokes(int num_strokes) {
  // One arm cycle every 2 s
  for (int i = 0; i < num_strokes * 50; i++) {
    const int phase = i % 50;
    const int swing = (phase < 25) ? phase : 50 - phase;
    const AccelRawData sample = {.x = (swing * 80) - 1000, .z = -300};
    workout_service_handle_accel(&sample, 1);
  }
}

PBL_TEST(workout_service, swimming_counts_strokes) {
  // Nothing to count for without a workout
  prv_swim_strokes(10);

  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Swimming));
  prv_swim_strokes(40);
  prv_inc_time(2 * PBL_SEC_PER_MIN);
  prv_inc_steps_and_put_event(100);

  WorkoutServiceMetrics metrics;
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  const int32_t strokes = metrics.steps;
  pbl_test_assert_within(strokes, 38, 41);

  pbl_test_assert(workout_service_pause_workout(true));
  prv_swim_strokes(10);
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  pbl_test_assert_eq(strokes, metrics.steps);

  pbl_test_assert(workout_service_stop_workout());
  pbl_test_assert_eq(strokes, s_saved_session.step_data.steps);

  // Other workouts count steps
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Cycling));
  prv_swim_strokes(10);
  pbl_test_assert(workout_service_get_current_workout_metrics(&metrics));
  pbl_test_assert_eq(0, metrics.steps);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(workout_service, stepless_workout_fills_heart_rate_gaps) {
  pbl_test_assert(workout_service_start_workout(ActivitySessionType_Strength));
  prv_put_bpm_event(140, CONF_HIGH);
  for (int i = 0; i < 60; i++) {
    prv_inc_time(10);
    prv_put_bpm_event(140, CONF_HIGH);
  }
  const int32_t hr_cal = 60 * activity_private_compute_active_calories_from_hr(140, 10000);
  int32_t kcal;
  workout_service_get_active_kcalories(&kcal);
  pbl_test_assert_eq(PBL_DIV_ROUND_CLOSEST(hr_cal, ACTIVITY_CALORIES_PER_KCAL), kcal);

  // The time off the wrist counts at the typical intensity
  prv_put_offwrist_event();
  prv_inc_time(10 * PBL_SEC_PER_MIN);
  const int32_t met_cal = activity_private_compute_active_calories_from_met(
      35, 10 * PBL_SEC_PER_MIN * PBL_MSEC_PER_SEC);
  workout_service_get_active_kcalories(&kcal);
  pbl_test_assert_eq(PBL_DIV_ROUND_CLOSEST(hr_cal + met_cal, ACTIVITY_CALORIES_PER_KCAL), kcal);
}
