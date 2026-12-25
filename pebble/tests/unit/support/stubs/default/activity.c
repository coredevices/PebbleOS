/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/util/time.h>

#include <pebble/services/activity/activity_private.h>

PBL_WEAK struct pbl_wire_channel activity_tracking_chan;

bool PBL_WEAK activity_tracking_on(void) {
  return true;
}

bool PBL_WEAK activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  return false;
}

bool PBL_WEAK activity_get_sessions(uint32_t *session_entries, ActivitySession *sessions) {
  return false;
}

bool PBL_WEAK activity_get_minute_heart_rate(uint8_t *heart_rate_bpm, uint32_t num_minutes,
                                             time_t utc_start) {
  return false;
}

bool PBL_WEAK activity_get_step_averages(enum pbl_weekday day_of_week,
                                         ActivityMetricAverages *averages) {
  return false;
}

void PBL_WEAK activity_metrics_prv_set_metric(ActivityMetric metric, enum pbl_weekday day,
                                              int32_t value) {
}

bool PBL_WEAK activity_prefs_tracking_is_enabled(void) {
  return false;
}

ActivitySessionType PBL_WEAK activity_prefs_get_recent_workout(unsigned index) {
  return ActivitySessionType_None;
}

void PBL_WEAK activity_prefs_add_recent_workout(ActivitySessionType type) {
}

ActivityInsightsStyle PBL_WEAK activity_prefs_get_insights_style(void) {
  return ActivityInsightsStyle_Standard;
}

uint16_t PBL_WEAK activity_prefs_get_activity_summary_minute(void) {
  return ACTIVITY_DEFAULT_SUMMARY_MINUTE;
}

ActivitySleepAlgorithm PBL_WEAK activity_prefs_get_sleep_algorithm(void) {
  return ActivitySleepAlgorithm_VanHees;
}

uint8_t PBL_WEAK activity_prefs_get_age_years(void) {
  return 30; // This is our current default
}

bool PBL_WEAK activity_prefs_heart_rate_is_enabled(void) {
  return true;
}

bool PBL_WEAK activity_prefs_spo2_is_enabled(void) {
  return false;
}

PBL_WEAK bool activity_get_metric_typical(ActivityMetric metric, enum pbl_weekday day,
                                          int32_t *value_out) {
  return false;
}

PBL_WEAK bool activity_get_metric_monthly_avg(ActivityMetric metric, int32_t *value_out) {
  return false;
}

PBL_WEAK uint32_t activity_private_compute_distance_mm(uint32_t steps, uint32_t ms) {
  return 0;
}

PBL_WEAK uint32_t activity_private_compute_active_calories(uint32_t distance_mm, uint32_t ms) {
  return 0;
}

PBL_WEAK uint32_t activity_private_compute_resting_calories(uint32_t elapsed_minutes) {
  return 0;
}

uint8_t PBL_WEAK activity_prefs_heart_get_resting_hr(void) {
  return 70;
}

uint8_t PBL_WEAK activity_prefs_heart_get_elevated_hr(void) {
  return 100;
}

uint8_t PBL_WEAK activity_prefs_heart_get_max_hr(void) {
  return 190;
}

uint8_t PBL_WEAK activity_prefs_heart_get_zone1_threshold(void) {
  return 130;
}

uint8_t PBL_WEAK activity_prefs_heart_get_zone2_threshold(void) {
  return 154;
}

uint8_t PBL_WEAK activity_prefs_heart_get_zone3_threshold(void) {
  return 172;
}

bool PBL_WEAK activity_is_initialized(void) {
  return true;
}

void PBL_WEAK activity_set_enabled(bool enabled) {
}

bool PBL_WEAK activity_start_tracking(bool test_mode) {
  return true;
}

bool PBL_WEAK activity_stop_tracking(void) {
  return true;
}
