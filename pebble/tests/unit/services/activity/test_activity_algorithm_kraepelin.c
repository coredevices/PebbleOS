/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/kraepelin/kraepelin.h>
#include <pbl/settings/settings.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/vanhees/vanhees.h>

#include <pbl_test.h>
#include <pebble/applib/accel_service.h>
#include <pebble/applib/data_logging.h>
#include <pebble/applib/health_service.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_algorithm.h>
#include <pebble/services/activity/activity_private.h>
#include <pebble/services/activity/kraepelin/activity_algorithm_kraepelin.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/data_logging/data_logging_service.h>
#include <pebble/services/hrm/hrm_manager_private.h>
#include <pebble/services/light_level.h>

// Stubs

// Fakes
#include <pbl/util/units.h>

#include <fake_accel_service.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <pebble/services/time.h>
#include <pebble/syscalls.h>

#define ASSERT_EQUAL_I(i1, i2, file, line)                                              \
  do {                                                                                  \
    if ((i1) != (i2)) {                                                                 \
      pbl_test_fail_at(file, line, "%s != %s: %lld != %lld", #i1, #i2, (long long)(i1), \
                       (long long)(i2));                                                \
    }                                                                                   \
  } while (0)

// Globals
AccelSamplingRate s_sample_rate;

static bool s_dls_created;
static DataLoggingSession *s_dls_session = (DataLoggingSession *)1;

// Logged items
static bool s_capture_dls_records = true;
static int s_num_dls_records;
static AlgMinuteDLSRecord s_dls_records[100];

// Which step count to return from pbl_kraepelin_analyze_samples()
static uint16_t s_alg_next_steps;

// Which vmc and orientation to return from pbl_kraepelin_minute_stats
static uint16_t s_alg_next_vmc;
static uint8_t s_alg_next_orientation;
static uint8_t s_alg_next_light;
static bool s_alg_next_plugged_in;

// Which walk and run in progress to return from pbl_kraepelin_get_step_activity()
static struct pbl_kraepelin_step_activity s_alg_next_walk;
static struct pbl_kraepelin_step_activity s_alg_next_run;

// HRM manager state
static HRMSessionRef s_hrm_next_session_ref;
static int s_hrm_live_subscriptions;
static uint16_t s_hrm_last_expire_s;
static bool s_hrm_activity_tracking_enabled;
static HRMActivityScene s_hrm_activity_scene;

// Sleep algorithm pref, and what the van Hees stub returns from pbl_vanhees_minute_update()
static ActivitySleepAlgorithm s_sleep_algorithm;
static bool s_vanhees_next_valid;
static bool s_vanhees_next_inactive;
static uint32_t s_vanhees_num_samples;

// Verdicts passed to pbl_kraepelin_set_sleep_minute() and not yet used by an update
static int s_kalg_num_pending_verdicts;
static bool s_kalg_last_verdict;
// Updates that had a verdict
static int s_kalg_num_verdict_updates;

static struct pbl_tm s_start_time_tm = {.tm_hour = 17, .tm_mday = 1, .tm_mon = 0, .tm_year = 115};

// ============================================================================================
// Misc stubs
uint32_t light_get_ambient_lux(void) {
  return s_alg_next_light << 4;
}

AmbientLightLevel light_level_to_enum(uint32_t light_level) {
  // Just return a predictable result to validate the unit tests
  return (light_level / ALG_RAW_LIGHT_SENSOR_DIVIDE_BY) % AMBIENT_LIGHT_LEVEL_ENUM_COUNT;
}

BatteryChargeState battery_get_charge_state(void) {
  BatteryChargeState state = {
    .charge_percent = 50,
    .is_charging = s_alg_next_plugged_in,
    .is_plugged = s_alg_next_plugged_in,
  };
  return state;
}

void pbl_kraepelin_enable_activity_tracking(struct pbl_kraepelin *kalg_state, bool enable,
                                            pbl_kraepelin_session_cb_t sessions_cb, void *context) {
  s_alg_next_walk = (struct pbl_kraepelin_step_activity){};
  s_alg_next_run = (struct pbl_kraepelin_step_activity){};
}

HRMSessionRef hrm_manager_subscribe_with_callback(AppInstallId app_id, uint32_t update_interval_s,
                                                  uint16_t expire_s, HRMFeature features,
                                                  bool low_latency, HRMSubscriberCallback callback,
                                                  void *context) {
  s_hrm_live_subscriptions++;
  s_hrm_last_expire_s = expire_s;
  return s_hrm_next_session_ref++;
}

bool sys_hrm_manager_unsubscribe(HRMSessionRef session) {
  pbl_test_assert(session < s_hrm_next_session_ref);
  pbl_test_assert(s_hrm_live_subscriptions > 0);
  s_hrm_live_subscriptions--;
  return true;
}

bool sys_hrm_manager_set_update_interval(HRMSessionRef session, uint32_t update_interval_s,
                                         uint16_t expire_s) {
  pbl_test_assert(session < s_hrm_next_session_ref);
  s_hrm_last_expire_s = expire_s;
  return true;
}

void hrm_manager_set_activity_scene(HRMActivityScene scene) {
  s_hrm_activity_scene = scene;
}

bool activity_prefs_hrm_activity_tracking_is_enabled(void) {
  return s_hrm_activity_tracking_enabled;
}

ActivitySleepAlgorithm activity_prefs_get_sleep_algorithm(void) {
  return s_sleep_algorithm;
}

bool activity_tracking_on(void) {
  return true;
}

// ------------------------------------------------------------------------------------
// Return true if the given activity type is a sleep activity
bool activity_sessions_prv_is_sleep_activity(ActivitySessionType activity_type) {
  switch (activity_type) {
    case ActivitySessionType_Sleep:
    case ActivitySessionType_RestfulSleep:
    case ActivitySessionType_Nap:
    case ActivitySessionType_RestfulNap:
      return true;
    case ActivitySessionType_Walk:
    case ActivitySessionType_Run:
    case ActivitySessionType_Open:
    case ActivitySessionType_Cycling:
    case ActivitySessionType_Strength:
    case ActivitySessionType_Swimming:
      return false;
    case ActivitySessionType_None:
    case ActivitySessionTypeCount:
      break;
  }
  pbl_panic();
}

// ------------------------------------------------------------------------------------
uint16_t s_activity_sessions_count;
ActivitySession s_activity_sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
void activity_sessions_prv_add_activity_session(ActivitySession *session) {
  // If this is a duplicate activity, ignore it
  ActivitySession *stored_session = s_activity_sessions;
  for (uint16_t i = 0; i < s_activity_sessions_count; i++, stored_session++) {
    if ((session->type == stored_session->type) &&
        (session->start_utc == stored_session->start_utc)) {
      return;
    }
  }

  // If no more room, fail
  if (s_activity_sessions_count >= ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT) {
    PBL_LOG_WRN("No more room for additional activities");
    return;
  }

  // Add this activity in
  s_activity_sessions[s_activity_sessions_count++] = *session;
}

// ------------------------------------------------------------------------------------
void activity_sessions_prv_delete_activity_session(ActivitySession *session) {
}

// =============================================================================================
// Data logging stubs
DataLoggingResult dls_log(DataLoggingSession *logging_session, const void *data,
                          uint32_t num_items) {
  if (!s_capture_dls_records) {
    return DATA_LOGGING_SUCCESS;
  }
  pbl_test_assert(s_dls_created);
  pbl_test_assert_ptr_eq(logging_session, s_dls_session);

  AlgMinuteDLSRecord *records = (AlgMinuteDLSRecord *)data;
  for (int i = 0; i < num_items; i++) {
    pbl_test_assert(s_num_dls_records < PBL_ARRAY_SIZE(s_dls_records));
    s_dls_records[s_num_dls_records++] = records[i];
  }

  return DATA_LOGGING_SUCCESS;
}

DataLoggingSession *dls_create(uint32_t tag, DataLoggingItemType item_type, uint16_t item_size,
                               bool buffered, bool resume, const Uuid *uuid) {
  s_dls_created = true;
  pbl_test_assert_eq(item_size, sizeof(AlgMinuteDLSRecord));

  return s_dls_session;
}

void dls_send_all_sessions(void) {
}

// ============================================================================================
// Activity service stubs
// --------------------------------------------------------------------------------------------
// Values to return from activity_private_get_.*()
static uint32_t s_activity_next_distance_mm;
static uint32_t s_activity_next_active_calories;
static uint32_t s_activity_next_resting_calories;
static uint32_t s_activity_next_heart_rate_bpm;
static uint32_t s_activity_next_heart_rate_zone;
static uint32_t s_activity_next_heart_rate_heart_rate_total_weight_x100;

uint32_t activity_metrics_prv_get_steps(void) {
  return 0;
}

uint32_t activity_metrics_prv_get_distance_mm(void) {
  return s_activity_next_distance_mm;
}

// --------------------------------------------------------------------------------------------
uint32_t activity_metrics_prv_get_resting_calories(void) {
  return s_activity_next_resting_calories;
}

// --------------------------------------------------------------------------------------------
uint32_t activity_metrics_prv_get_active_calories(void) {
  return s_activity_next_active_calories;
}

HRZone activity_metrics_prv_get_hr_zone(void) {
  return s_activity_next_heart_rate_zone;
}

void activity_metrics_prv_get_median_hr_bpm(int32_t *median, int32_t *total_weight) {
  if (median) {
    *median = s_activity_next_heart_rate_bpm;
  }
  if (total_weight) {
    *total_weight = s_activity_next_heart_rate_heart_rate_total_weight_x100;
  }
}

void activity_metrics_prv_get_spo2_sample(uint8_t *percent_out, uint8_t *quality_out) {
  *percent_out = 0;
  *quality_out = 0;
}

void activity_metrics_prv_reset_hr_stats(void) {
  s_activity_next_heart_rate_bpm = 0;
  s_activity_next_heart_rate_zone = 0;
}

void activity_metrics_prv_set_hrm_worn_status(time_t now_utc, bool is_offwrist) {
}

bool activity_metrics_prv_is_hrm_offwrist(time_t now_utc) {
  return false;
}

// =============================================================================================
// Algorithm stubs
uint32_t pbl_kraepelin_state_size(void) {
  return 1;
}

bool pbl_kraepelin_init(struct pbl_kraepelin *state, const struct pbl_kraepelin_params *params,
                        pbl_kraepelin_stats_cb_t stats_cb) {
  return true;
}

uint32_t pbl_kraepelin_analyze_samples(struct pbl_kraepelin *state,
                                       const struct pbl_kraepelin_sample *data,
                                       uint32_t num_samples, uint32_t *consumed_samples) {
  *consumed_samples = 0;
  return s_alg_next_steps;
}

void pbl_kraepelin_minute_stats(struct pbl_kraepelin *state, uint16_t *vmc, uint8_t *orientation,
                                bool *still) {
  *vmc = s_alg_next_vmc;
  *orientation = s_alg_next_orientation;
  *still = false;
}

void pbl_kraepelin_activities_update(struct pbl_kraepelin *state, time_t utc_now, uint16_t steps,
                                     uint16_t vmc, uint8_t orientation, bool definitely_not_worn,
                                     uint32_t resting_calories, uint32_t active_calories,
                                     uint32_t distance_mm, bool shutting_down,
                                     pbl_kraepelin_session_cb_t sessions_cb, void *context) {
  pbl_test_assert(s_kalg_num_pending_verdicts <= 1);
  s_kalg_num_verdict_updates += s_kalg_num_pending_verdicts;
  s_kalg_num_pending_verdicts = 0;
}

void pbl_kraepelin_set_sleep_minute(struct pbl_kraepelin *state, bool asleep) {
  s_kalg_num_pending_verdicts++;
  s_kalg_last_verdict = asleep;
}

uint32_t pbl_vanhees_state_size(void) {
  return 1;
}

void pbl_vanhees_init(struct pbl_vanhees *state) {
}

void pbl_vanhees_analyze_samples(struct pbl_vanhees *state,
                                 const struct pbl_vanhees_sample *samples, uint32_t num_samples) {
  s_vanhees_num_samples += num_samples;
}

bool pbl_vanhees_minute_update(struct pbl_vanhees *state, bool *inactive) {
  *inactive = s_vanhees_next_valid && s_vanhees_next_inactive;
  return s_vanhees_next_valid;
}

time_t pbl_kraepelin_activity_last_processed_time(struct pbl_kraepelin *state,
                                                  enum pbl_kraepelin_activity activity) {
  return pbl_realtime();
}

void pbl_kraepelin_get_step_activity(struct pbl_kraepelin *state,
                                     enum pbl_kraepelin_activity activity,
                                     struct pbl_kraepelin_step_activity *step_activity) {
  *step_activity = (activity == PBL_KRAEPELIN_ACTIVITY_RUN) ? s_alg_next_run : s_alg_next_walk;
}

// Set these to simulate a sleep session (that should result in zeroing out any steps taken)
static time_t s_kalg_sleep_start_utc;
static uint16_t s_kalg_sleep_m;

void pbl_kraepelin_get_sleep_stats(struct pbl_kraepelin *alg_state,
                                   struct pbl_kraepelin_sleep_stats *stats) {
  time_t now = pbl_realtime();
  if (s_kalg_sleep_start_utc == 0 || now < s_kalg_sleep_start_utc + PBL_SEC_PER_HOUR) {
    // We are before the requested sleep time
    *stats = (struct pbl_kraepelin_sleep_stats){};
  } else {
    // We are somewhere after the start of sleep
    time_t sleep_end = s_kalg_sleep_start_utc + s_kalg_sleep_m * PBL_SEC_PER_MIN;
    if (now < sleep_end + PBL_KRAEPELIN_MAX_UNCERTAIN_SLEEP_M) {
      // Still haven't detected the end of sleep, the last PBL_KRAEPELIN_MAX_UNCERTAIN_SLEEP_M
      // minutes are uncertain
      *stats = (struct pbl_kraepelin_sleep_stats){
        .sleep_start_utc = s_kalg_sleep_start_utc,
        .sleep_len_m =
            (now - s_kalg_sleep_start_utc) / PBL_SEC_PER_MIN - PBL_KRAEPELIN_MAX_UNCERTAIN_SLEEP_M,
        .uncertain_start_utc = now - PBL_KRAEPELIN_MAX_UNCERTAIN_SLEEP_M * PBL_SEC_PER_MIN,
      };
    } else {
      // The sleep was in the past and has ended
      *stats = (struct pbl_kraepelin_sleep_stats){
        .sleep_start_utc = s_kalg_sleep_start_utc,
        .sleep_len_m = s_kalg_sleep_m,
        .uncertain_start_utc = 0,
      };
    }
  }
}

// --------------------------------------------------------------------------------------------
// Create sample data for testing sleep and data logging
static void prv_create_test_data(uint32_t num_minutes, AlgMinuteDLSSample *minute_data) {
  uint16_t next_vmc = 0;
  uint8_t next_orient = 1;
  uint8_t next_light = 2;
  uint16_t next_active_calories = 3;
  uint16_t next_resting_calories = 4;
  uint16_t next_distance_cm = 5;
  uint8_t next_heart_rate_bpm = 6;
  uint8_t next_heart_rate_heart_rate_total_weight_x100 = 7;
  uint8_t next_heart_rate_zone = 8;

  bool next_plugged_in = false;
  for (int i = 0; i < num_minutes; i++) {
    minute_data[i] = (AlgMinuteDLSSample){};
    minute_data[i].base.steps = i;
    minute_data[i].base.vmc = next_vmc++;
    if (next_vmc == 65533) {
      // Make sure combinations of vmc/orient are mostly unique, so don't wrap at the same
      // module 256 boundary.
      next_vmc = 0;
    }
    minute_data[i].base.orientation = next_orient++;
    minute_data[i].base.light = next_light++;
    minute_data[i].base.plugged_in = next_plugged_in;
    next_plugged_in = !next_plugged_in;

    minute_data[i].active_calories = next_active_calories++;
    minute_data[i].resting_calories = next_resting_calories++;
    minute_data[i].distance_cm = next_distance_cm++;
    minute_data[i].base.active =
        (minute_data[i].base.steps >= ACTIVITY_ACTIVE_MINUTE_MIN_STEPS) ? 1 : 0;
    minute_data[i].heart_rate_bpm = next_heart_rate_bpm++;
    minute_data[i].heart_rate_total_weight_x100 = next_heart_rate_heart_rate_total_weight_x100++;
    minute_data[i].heart_rate_zone = next_heart_rate_zone++;
  }
}

// --------------------------------------------------------------------------------------------
// Feed in sleep data
static void prv_feed_minute_data(uint32_t num_minutes, AlgMinuteDLSSample *minute_data,
                                 bool simulate_bg_delays) {
  // Call the minute handler, which computes the minute stats and saves them to data logging
  // as well as the sleep PFS file.
  for (int i = 0; i < num_minutes; i++) {
    fake_rtc_increment_time(PBL_SEC_PER_MIN);
    s_alg_next_steps = minute_data[i].base.steps;
    AccelRawData samples[100] = {};
    uint64_t timestamp = 0;
    // Calling activity_algorithm_handle_accel() on our stub algorithm gives it the step
    // counts for this minute
    activity_algorithm_handle_accel(samples, s_sample_rate, timestamp);

    // Are we simulating delays in SysWorkq processing?
    int delay = 0;
    if (simulate_bg_delays) {
      delay = (((i / ALG_MINUTES_PER_FILE_RECORD) + 1) % 30);
      pbl_realtime_set(pbl_realtime() + delay);
    }
    s_alg_next_vmc = minute_data[i].base.vmc;
    s_alg_next_orientation = minute_data[i].base.orientation;
    s_alg_next_light = minute_data[i].base.light;
    s_alg_next_plugged_in = minute_data[i].base.plugged_in;
    s_activity_next_distance_mm += minute_data[i].distance_cm * 10;
    s_activity_next_resting_calories += minute_data[i].resting_calories;
    s_activity_next_active_calories += minute_data[i].active_calories;
    s_activity_next_heart_rate_bpm = minute_data[i].heart_rate_bpm;
    s_activity_next_heart_rate_heart_rate_total_weight_x100 =
        minute_data[i].heart_rate_total_weight_x100;
    s_activity_next_heart_rate_zone = minute_data[i].heart_rate_zone;
    AlgMinuteRecord minute_record = {};
    activity_algorithm_minute_handler(pbl_realtime(), &minute_record);
    if (simulate_bg_delays) {
      pbl_realtime_set(pbl_realtime() - delay);
    }
  }
}

// =============================================================================================
// Start of unit tests
PBL_TEST_SETUP(activity_algorithm_kraepelin) {
  time_t utc_sec = pbl_mktime(&s_start_time_tm);
  fake_rtc_init(100 /*initial_ticks*/, utc_sec);

  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");

  // Init the algorithm
  s_activity_next_resting_calories = 0;
  s_activity_next_distance_mm = 0;
  s_activity_next_active_calories = 0;
  s_activity_next_heart_rate_bpm = 0;
  s_activity_next_heart_rate_zone = 0;
  s_kalg_sleep_start_utc = 0;
  s_kalg_sleep_m = 0;
  s_alg_next_walk = (struct pbl_kraepelin_step_activity){};
  s_alg_next_run = (struct pbl_kraepelin_step_activity){};
  s_hrm_next_session_ref = 1;
  s_hrm_live_subscriptions = 0;
  s_hrm_last_expire_s = 0;
  s_hrm_activity_tracking_enabled = true;
  s_hrm_activity_scene = HRMActivityScene_Default;
  s_sleep_algorithm = ActivitySleepAlgorithm_Kraepelin;
  s_vanhees_next_valid = false;
  s_vanhees_next_inactive = false;
  s_vanhees_num_samples = 0;
  s_kalg_num_pending_verdicts = 0;
  s_kalg_num_verdict_updates = 0;
  activity_algorithm_init(&s_sample_rate);
}

// ---------------------------------------------------------------------------------------
PBL_TEST_TEARDOWN(activity_algorithm_kraepelin) {
  fake_sys_work_callbacks_invoke_pending();
  activity_algorithm_deinit();
}

// ---------------------------------------------------------------------------------------
// Test to make sure that the minute data gets sent to data logging correctly
PBL_TEST(activity_algorithm_kraepelin, data_logging_test) {
  const int k_num_records = 2;
  const int num_minutes = k_num_records * ALG_MINUTES_PER_DLS_RECORD;

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Call the minute handler, which computes the minute stats and saves them to data logging
  // as well as the minute data settings file.
  prv_feed_minute_data(num_minutes, minute_data, false /*simulate_bg_delays*/);

  // Make sure the correct data got saved to data logging
  pbl_test_assert_eq(s_num_dls_records, 2);
  for (int j = 0; j < k_num_records; j++) {
    pbl_test_assert_eq(s_dls_records[j].hdr.version, ALG_DLS_MINUTES_RECORD_VERSION);
    for (int i = 0; i < ALG_MINUTES_PER_DLS_RECORD; i++) {
      pbl_test_assert_mem_eq(&s_dls_records[j].samples[i],
                             &minute_data[(j * ALG_MINUTES_PER_DLS_RECORD) + i],
                             sizeof(minute_data[i]));
    }
  }
}

// ------------------------------------------------------------------------------------
static void prv_assert_minute_data(HealthMinuteData *actual, AlgMinuteDLSSample *expected) {
  pbl_test_assert_eq(actual->steps, expected->base.steps);
  pbl_test_assert_eq(actual->orientation, expected->base.orientation);
  pbl_test_assert_eq(actual->vmc, expected->base.vmc);
  pbl_test_assert_eq(actual->light,
                     light_level_to_enum(expected->base.light * ALG_RAW_LIGHT_SENSOR_DIVIDE_BY));
  pbl_test_assert_eq(actual->heart_rate_bpm, expected->heart_rate_bpm);
}

// ---------------------------------------------------------------------------------------
// Test to make sure that when we re-boot we correctly get the saved minute data
PBL_TEST(activity_algorithm_kraepelin, minute_data_after_boot) {
  const int num_minutes = 4 * PBL_MIN_PER_HOUR;
  time_t start_utc = pbl_realtime();

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Write first half of the data
  prv_feed_minute_data(num_minutes / 2, minute_data, false /*simulate_bg_delays*/);

  // Now, simulate a reboot, re-initialize of the algorithm. This will trigger a re-read
  // of the sleep data file
  activity_algorithm_deinit();
  activity_algorithm_init(&s_sample_rate);

  // Write the rest of the data
  int start_idx = num_minutes / 2;
  prv_feed_minute_data(num_minutes / 2, minute_data + start_idx, false /*simulate_bg_delays*/);

  // Retrieve all the minute data and verify the contents
  HealthMinuteData retrieve[num_minutes];
  uint32_t num_records = num_minutes;
  time_t start = start_utc;
  activity_algorithm_get_minute_history(retrieve, &num_records, &start);
  pbl_test_assert_eq(num_records, num_minutes);
  pbl_test_assert_eq(start, start_utc);
  for (int i = 0; i < num_minutes; i++) {
    prv_assert_minute_data(&retrieve[i], &minute_data[i]);
  }
}

// ---------------------------------------------------------------------------------------
// Test to make sure that the minute data file gets compacted correctly. If we write more than
// ALG_MINUTE_DATA_FILE_LEN worth of data to the sleep file, it's size should be capped at
// ALG_MINUTE_DATA_FILE_LEN and we should be able to successfully read back the most recent
// data we wrote.
PBL_TEST(activity_algorithm_kraepelin, sleep_data_compaction_test) {
  const int num_minutes = ALG_SLEEP_HISTORY_HOURS_FOR_TODAY * PBL_MIN_PER_HOUR;

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Fill with garbage for more than ALG_MINUTE_DATA_FILE_LEN to force us to
  // chop off old data.
  s_capture_dls_records = false;
  uint32_t max_minutes = ALG_MINUTE_DATA_FILE_LEN * 3 / 2 / sizeof(AlgMinuteFileSample);
  // Make sure it's a multiple of ALG_MINUTES_PER_RECORD
  max_minutes = (max_minutes / ALG_MINUTES_PER_FILE_RECORD) * ALG_MINUTES_PER_FILE_RECORD;
  for (int i = 0; i < max_minutes; i++) {
    fake_rtc_increment_time(PBL_SEC_PER_MIN);
    s_alg_next_steps = 0x1234;
    AccelRawData samples[100] = {};
    uint64_t timestamp = 0;
    activity_algorithm_handle_accel(samples, s_sample_rate, timestamp);

    s_alg_next_vmc = 0x11;
    s_alg_next_orientation = 0x22;
    AlgMinuteRecord minute_record = {};
    activity_algorithm_minute_handler(pbl_realtime(), &minute_record);
  }

  // Get the size of the sleep data and make sure it is within the expected range
  uint32_t num_records;
  uint32_t data_bytes;
  uint32_t minutes;
  bool success = activity_algorithm_minute_file_info(false /*compact_first*/, &num_records,
                                                     &data_bytes, &minutes);
  pbl_test_assert(success);
  pbl_test_assert(data_bytes < ALG_MINUTE_DATA_FILE_LEN &&
                  data_bytes > ALG_MINUTE_DATA_FILE_LEN / 2);
  pbl_test_assert(minutes < ALG_MINUTE_FILE_MAX_ENTRIES * ALG_MINUTES_PER_FILE_RECORD);
  pbl_test_assert(minutes > ALG_MINUTE_FILE_MAX_ENTRIES * ALG_MINUTES_PER_FILE_RECORD / 2);

  // Now, put in our expected data
  // Call the minute handler, which computes the minute stats and saves them to data logging
  // as well as the sleep PFS file.
  time_t start_of_data_utc = pbl_realtime();
  prv_feed_minute_data(num_minutes, minute_data, false /*simulate_bg_delays*/);

  // Retrieve the minute data now
  HealthMinuteData retrieve[num_minutes];
  num_records = num_minutes;
  time_t start =
      start_of_data_utc; // starting just past the minute to test that &start gets updated
  activity_algorithm_get_minute_history(retrieve, &num_records, &start);
  pbl_test_assert_eq(num_records, num_minutes);
  pbl_test_assert_eq(start, start_of_data_utc);
  for (int i = 0; i < num_minutes; i++) {
    prv_assert_minute_data(&retrieve[i], &minute_data[i]);
  }
}

// ---------------------------------------------------------------------------------------
// Test that the call to retrieve minute history from flash works correctly
PBL_TEST(activity_algorithm_kraepelin, get_flash_minute_history) {
  const int num_minutes = 4 * PBL_MIN_PER_HOUR;
  time_t start_utc = pbl_realtime();

  // Let's start time not on a 15 minute boundary to aggravate the get_minute logic
  start_utc += 7 * PBL_SEC_PER_MIN;
  pbl_realtime_set(start_utc);

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Call the minute handler, which computes the minute stats and saves them to data logging
  // as well as to the sleep PFS file.
  prv_feed_minute_data(num_minutes, minute_data, false /*simulate_bg_delays*/);

  // Retrieve all of the minute data at once
  HealthMinuteData retrieve[num_minutes * 2];
  uint32_t num_records = num_minutes;
  time_t start = start_utc + 5; // starting just past the minute to test that &start gets updated
  activity_algorithm_get_minute_history(retrieve, &num_records, &start);
  pbl_test_assert_eq(num_records, num_minutes);
  pbl_test_assert_eq(start, start_utc);
  for (int i = 0; i < num_minutes; i++) {
    prv_assert_minute_data(&retrieve[i], &minute_data[i]);
  }

  // Retrieve, trying to start from a lot farther back, it should return the UTC of the first
  // record available. Also ask for more than what is available
  num_records = num_minutes * 2;
  start = start_utc - PBL_SEC_PER_DAY;
  activity_algorithm_get_minute_history(retrieve, &num_records, &start);
  pbl_test_assert_eq(num_records, num_minutes);
  pbl_test_assert_eq(start, start_utc);
  for (int i = 0; i < num_minutes; i++) {
    prv_assert_minute_data(&retrieve[i], &minute_data[i]);
  }

  // Retrieve a little (10 minutes) at a time
  int num_records_left = num_minutes;
  int num_records_found = 0;
  start = start_utc;
  while (num_records_left) {
    uint32_t chunk;
    chunk = PBL_MIN(10, num_records_left);
    time_t first_ts = start;
    activity_algorithm_get_minute_history(&retrieve[num_records_found], &chunk, &first_ts);
    pbl_test_assert_eq(start, first_ts);
    num_records_left -= chunk;
    num_records_found += chunk;
    start += chunk * PBL_SEC_PER_MIN;
  }
  pbl_test_assert_eq(num_records_found, num_minutes);
  for (int i = 0; i < num_minutes; i++) {
    prv_assert_minute_data(&retrieve[i], &minute_data[i]);
  }
}

// ---------------------------------------------------------------------------------------
// Heart rates are indexed from the requested start, from both flash and RAM, with minutes
// before the first record left at 0
PBL_TEST(activity_algorithm_kraepelin, get_minute_heart_rate) {
  const int num_minutes = 4 * PBL_MIN_PER_HOUR;
  const int num_empty = 30;
  time_t start_utc = pbl_realtime();

  // Not on a 15 minute boundary, so the latest minutes are still in RAM
  start_utc += 7 * PBL_SEC_PER_MIN;
  pbl_realtime_set(start_utc);

  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);
  prv_feed_minute_data(num_minutes, minute_data, false /*simulate_bg_delays*/);

  uint8_t bpm[num_empty + num_minutes];
  memset(bpm, 0xA5, sizeof(bpm));
  // Starting just past the minute to test that it is rounded down
  const time_t start = start_utc - (num_empty * PBL_SEC_PER_MIN) + 5;
  pbl_test_assert(activity_algorithm_get_minute_heart_rate(bpm, PBL_ARRAY_SIZE(bpm), start));
  for (int i = 0; i < num_empty; i++) {
    pbl_test_assert_eq(bpm[i], 0);
  }
  for (int i = 0; i < num_minutes; i++) {
    pbl_test_assert_eq(bpm[num_empty + i], minute_data[i].heart_rate_bpm);
  }
}

// ---------------------------------------------------------------------------------------
// Test that retrieving the most recent minute history works correctly. This test insures that
// we correctly include the minute history that has not yet been saved to flash
PBL_TEST(activity_algorithm_kraepelin, get_ram_minute_history) {
  const int num_minutes = 1 * PBL_MIN_PER_HOUR;
  time_t start_utc = pbl_realtime();

  // Let's start time not on a 15 minute boundary to aggravate the get_minute logic
  start_utc += 7 * PBL_SEC_PER_MIN;
  pbl_realtime_set(start_utc);

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Call the minute handler to feed in enough data to write to flash. This computes the minute
  // stats and saves them to data logging as well as to the sleep PFS file.
  prv_feed_minute_data(ALG_MINUTES_PER_FILE_RECORD, minute_data, false /*simulate_bg_delays*/);
  uint32_t next_write_minute_idx = ALG_MINUTES_PER_FILE_RECORD;

  // Once a minute, retrieve the last ALG_MINUTES_PER_RECORD minutes of data. We should
  // get ALG_MINUTES_PER_RECORD records each time. We know that the activity algorithm code only
  // writes a new minute data record to flash once every ALG_MINUTES_PER_RECORD minutes, but
  // the records that are not yet saved to flash should be correctly retrieved from RAM.
  time_t oldest_to_fetch = pbl_realtime() - (ALG_MINUTES_PER_FILE_RECORD * PBL_SEC_PER_MIN);
  uint32_t next_read_minute_idx = 0;
  for (int i = 0; i < ALG_MINUTES_PER_FILE_RECORD;
       i++, oldest_to_fetch += PBL_SEC_PER_MIN, next_read_minute_idx++, next_write_minute_idx++) {
    // Ask for the last ALG_MINUTES_PER_RECORD minutes of data
    uint32_t num_records = ALG_MINUTES_PER_FILE_RECORD;
    time_t start = oldest_to_fetch;
    HealthMinuteData received_records[ALG_MINUTES_PER_FILE_RECORD];
    activity_algorithm_get_minute_history(received_records, &num_records, &start);

    pbl_test_assert_eq(num_records, ALG_MINUTES_PER_FILE_RECORD);
    pbl_test_assert_eq(start, oldest_to_fetch);

    printf("\nReceived %d minute records", (int)num_records);
    for (int j = 0; j < num_records; j++) {
      printf("\nRecord:%d, steps: %d", j, (int)received_records[j].steps);
    }

    // Verify the contents of the records
    for (int j = 0; j < num_records; j++) {
      prv_assert_minute_data(&received_records[j], &minute_data[next_read_minute_idx + j]);
    }

    // Advance another minute. It doesn't matter what data we feed in
    prv_feed_minute_data(1, minute_data + next_write_minute_idx, false /*simulate_bg_delays*/);
  }

  // Let's add data for a partial minute and make sure that gets returned
  const int exp_steps = 23;
  oldest_to_fetch = pbl_realtime() - PBL_SEC_PER_MIN;
  fake_rtc_increment_time(30); // 30 seconds
  s_alg_next_steps = exp_steps;
  AccelRawData samples[100] = {};
  uint64_t timestamp = 0;
  // Calling activity_algorithm_handle_accel() on our stub algorithm registers the new steps
  // counts for this minute
  activity_algorithm_handle_accel(samples, s_sample_rate, timestamp);

  // Fetch the last whole minute plus this partial minute
  time_t start = oldest_to_fetch;
  uint32_t num_records = 2;
  HealthMinuteData received_records[num_records];
  activity_algorithm_get_minute_history(received_records, &num_records, &start);
  pbl_test_assert_eq(num_records, 2);
  pbl_test_assert_eq(start, oldest_to_fetch);
  prv_assert_minute_data(&received_records[0],
                         &minute_data[next_read_minute_idx + ALG_MINUTES_PER_FILE_RECORD - 1]);
  pbl_test_assert_eq(received_records[1].steps, exp_steps);
}

// ---------------------------------------------------------------------------------------
// Test the logic that detects naps. This logic is performed by the
// prv_sleep_sessions_post_process() method.
PBL_TEST(activity_algorithm_kraepelin, sleep_post_process) {
  // NOTE: All tests by default start at 5pm. Let's advance time to 9pm to give us more
  // time to test the various nap scenarios
  time_t now_utc = pbl_realtime();
  now_utc += 4 * PBL_SEC_PER_HOUR;
  pbl_realtime_set(now_utc);
  time_t start_of_today = time_util_get_midnight_of(now_utc);

  { // Create a 2 hour session at 1pm ==> should be a nap
    ActivitySession sessions[] = {
      {
        .start_utc = start_of_today + (13 * PBL_SEC_PER_HOUR), // 1pm
        .length_min = 2 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
      },
      {
        .start_utc = start_of_today + (13 * PBL_SEC_PER_HOUR) + (15 * PBL_SEC_PER_MIN), // 1:15pm
        .length_min = 20,
        .type = ActivitySessionType_RestfulSleep,
      },
    };

    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Nap);
    pbl_test_assert_eq(sessions[1].type, ActivitySessionType_RestfulNap);
  }

  { // Create a 4 hour session at 1pm ==> should be regular sleep
    ActivitySession sessions[] = {
      {
        .start_utc = start_of_today + (13 * (PBL_SEC_PER_HOUR)), // 1pm
        .length_min = 4 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
      },
    };

    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Sleep);
  }

  { // Create two 2 hour sessions, they should both be considered as separate naps
    ActivitySession sessions[] = {
      {
        .start_utc = start_of_today + (13 * PBL_SEC_PER_HOUR), // 1pm
        .length_min = 2 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
      },
      {
        .start_utc = start_of_today + (17 * PBL_SEC_PER_HOUR), // 5pm
        .length_min = 2 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
      },
    };

    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Nap);
    pbl_test_assert_eq(sessions[1].type, ActivitySessionType_Nap);
  }

  { // Create a 2 hour session that ends after 9pm ==> should be regular sleep
    ActivitySession sessions[] = {
      {
        .start_utc = start_of_today + (20 * PBL_SEC_PER_HOUR), // 8pm
        .length_min = 2 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
      },
    };

    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Sleep);
  }

  { // Create a 2 hour session that starts before 12pm ==> should be regular sleep
    ActivitySession sessions[] = {
      {
        .start_utc = start_of_today + (11 * PBL_SEC_PER_HOUR), // 11am
        .length_min = 2 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
      },
    };

    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Sleep);
  }

  { // Create a 2 hour session that is still on-going - should register as normal sleep
    time_t sleep_start_utc = now_utc - (2 * PBL_SEC_PER_HOUR);
    ActivitySession sessions[] = {
      {
        .start_utc = sleep_start_utc,
        .length_min = 2 * PBL_MIN_PER_HOUR,
        .type = ActivitySessionType_Sleep,
        .ongoing = true,
      },
      {
        .start_utc = sleep_start_utc + (15 * PBL_SEC_PER_MIN),
        .length_min = 20,
        .type = ActivitySessionType_RestfulSleep,
        .ongoing = true,
      },
    };
    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Sleep);
    pbl_test_assert_eq(sessions[1].type, ActivitySessionType_RestfulSleep);
  }

  { // Create a 2h 39m  session that starts at 11:59pm ==> should be regular sleep
    ActivitySession sessions[] = {
      {
        .start_utc = start_of_today - (1 * PBL_SEC_PER_MIN), // 11:59pm
        .length_min = (2 * PBL_MIN_PER_HOUR) + 39,
        .type = ActivitySessionType_Sleep,
      },
    };

    uint16_t session_entries = PBL_ARRAY_SIZE(sessions);
    activity_algorithm_post_process_sleep_sessions(session_entries, sessions);
    pbl_test_assert_eq(sessions[0].type, ActivitySessionType_Sleep);
  }
}

// ---------------------------------------------------------------------------------------
// Test to make sure we don't get steps counted while sleeping
PBL_TEST(activity_algorithm_kraepelin, steps_during_sleep) {
  const int num_minutes = 120;

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Zero out the first hour of data. The sleep algorithm takes an hour to figure out that
  // you are sleeping, so it has no chance of zeroing out all the steps in that first hour.
  for (int i = 0; i < 60; i++) {
    minute_data[i].base.steps = 0;
  }

  // -------------------------------------------------------------------------------
  // Set to not sleeping
  s_kalg_sleep_start_utc = 0;
  s_kalg_sleep_m = 0;

  activity_algorithm_metrics_changed_notification();
  uint32_t steps_awake_60m;
  uint32_t steps_awake_100m;
  uint32_t steps_awake_120m;

  // Call the minute handler, which should zero out steps that occur while sleeping
  prv_feed_minute_data(60, &minute_data[0], false /*simulate_bg_delays*/);
  activity_algorithm_get_steps(&steps_awake_60m);

  prv_feed_minute_data(40, &minute_data[60], false /*simulate_bg_delays*/);
  activity_algorithm_get_steps(&steps_awake_100m);

  prv_feed_minute_data(20, &minute_data[100], false /*simulate_bg_delays*/);
  activity_algorithm_get_steps(&steps_awake_120m);

  // We should get steps counted while not sleeping
  printf("\nWhile awake: ");
  printf("\n  Counted %d steps first 60m", steps_awake_60m);
  printf("\n  Counted %d steps next 40m", steps_awake_100m - steps_awake_60m);
  printf("\n  Counted %d steps last 20m", steps_awake_120m - steps_awake_100m);
  printf("\n  Total: %d\n", steps_awake_120m);

  // Compute the expected number of steps
  int exp_steps = 0;
  for (int i = 0; i < num_minutes; i++) {
    exp_steps += minute_data[i].base.steps;
  }
  pbl_test_assert_eq(steps_awake_120m, exp_steps);

  // -------------------------------------------------------------------------------
  // Try again while sleeping
  time_t start_utc = pbl_realtime();

  // Set to sleeping for the first 100 minutes
  s_kalg_sleep_start_utc = start_utc;
  s_kalg_sleep_m = 100;

  activity_algorithm_metrics_changed_notification();
  uint32_t steps_asleep_60m;
  uint32_t steps_asleep_100m;
  uint32_t steps_asleep_120m;

  // Call the minute handler, which should zero out steps that occur while sleeping
  prv_feed_minute_data(60, &minute_data[0], false /*simulate_bg_delays*/);
  activity_algorithm_get_steps(&steps_asleep_60m);

  prv_feed_minute_data(40, &minute_data[60], false /*simulate_bg_delays*/);
  activity_algorithm_get_steps(&steps_asleep_100m);

  prv_feed_minute_data(20, &minute_data[100], false /*simulate_bg_delays*/);
  activity_algorithm_get_steps(&steps_asleep_120m);

  // We should get steps counted while not sleeping
  printf("\nWhile asleep in the first 100m: ");
  printf("\n  Counted %d steps first 60m", steps_asleep_60m);
  printf("\n  Counted %d steps next 40m", steps_asleep_100m - steps_asleep_60m);
  printf("\n  Counted %d steps last 20m", steps_asleep_120m - steps_asleep_100m);
  printf("\n  Total: %d\n", steps_asleep_120m);

  // We should only get the steps counted from the last 20 minutes after waking
  pbl_test_assert_eq(steps_asleep_120m, steps_awake_120m - steps_awake_100m);
}

// ---------------------------------------------------------------------------------------
// Test to make sure that the minute data we save has no steps during sleep
PBL_TEST(activity_algorithm_kraepelin, minute_data_steps_during_sleep) {
  const int num_minutes = 120;

  // The test data
  AlgMinuteDLSSample minute_data[num_minutes];
  prv_create_test_data(num_minutes, minute_data);

  // Zero out the first hour of data. The sleep algorithm takes an hour to figure out that
  // you are sleeping, so it has no chance of zeroing out all the steps in that first hour.
  for (int i = 0; i < 60; i++) {
    minute_data[i].base.steps = 0;
  }

  time_t start_utc = pbl_realtime();

  // Set to sleeping for the first 100 minutes
  s_kalg_sleep_start_utc = start_utc;
  s_kalg_sleep_m = 100;

  // Write the data out
  prv_feed_minute_data(num_minutes, minute_data, false /*simulate_bg_delays*/);

  // Retrieve all the minute data and verify the contents
  HealthMinuteData retrieve[num_minutes];
  uint32_t num_records = num_minutes;
  time_t start = start_utc;
  activity_algorithm_get_minute_history(retrieve, &num_records, &start);
  pbl_test_assert_eq(num_records, num_minutes);
  pbl_test_assert_eq(start, start_utc);
  for (int i = 0; i < num_minutes; i++) {
    // If this is during the sleep period, steps should be 0
    if (i < 100) {
      pbl_test_assert_eq(retrieve[i].steps, 0);
    } else {
      pbl_test_assert_eq(retrieve[i].steps, minute_data[i].base.steps);
    }
    pbl_test_assert_eq(retrieve[i].orientation, minute_data[i].base.orientation);
    pbl_test_assert_eq(retrieve[i].vmc, minute_data[i].base.vmc);
    pbl_test_assert_eq(retrieve[i].light, light_level_to_enum(minute_data[i].base.light *
                                                              ALG_RAW_LIGHT_SENSOR_DIVIDE_BY));
    pbl_test_assert_eq(retrieve[i].heart_rate_bpm, minute_data[i].heart_rate_bpm);
  }
}

// ---------------------------------------------------------------------------------------
// Run the minute handler with the given walk and run in progress
static void prv_feed_step_activities(uint32_t walk_len_m, bool walk_active, uint32_t run_len_m,
                                     bool run_active) {
  fake_rtc_increment_time(PBL_SEC_PER_MIN);
  const time_t now = pbl_realtime();

  s_alg_next_walk = (struct pbl_kraepelin_step_activity){};
  if (walk_len_m != 0) {
    s_alg_next_walk = (struct pbl_kraepelin_step_activity){
      .start_utc = now - walk_len_m * PBL_SEC_PER_MIN,
      .len_sec = walk_len_m * PBL_SEC_PER_MIN,
      .active = walk_active,
    };
  }
  s_alg_next_run = (struct pbl_kraepelin_step_activity){};
  if (run_len_m != 0) {
    s_alg_next_run = (struct pbl_kraepelin_step_activity){
      .start_utc = now - run_len_m * PBL_SEC_PER_MIN,
      .len_sec = run_len_m * PBL_SEC_PER_MIN,
      .active = run_active,
    };
  }

  AlgMinuteRecord minute_record = {};
  activity_algorithm_minute_handler(now, &minute_record);
}

// ---------------------------------------------------------------------------------------
// A walk in progress turns the HRM on once it is 3 minutes long, until it ends.
PBL_TEST(activity_algorithm_kraepelin, hrm_follows_step_activity) {
  prv_feed_step_activities(0, false, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);

  prv_feed_step_activities(1, true, 0, false);
  prv_feed_step_activities(2, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);

  // Not taken on an inactive minute
  prv_feed_step_activities(3, false, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);

  prv_feed_step_activities(4, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Walk);

  // Kept during a pause
  prv_feed_step_activities(5, false, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);

  prv_feed_step_activities(0, false, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Default);
}

// ---------------------------------------------------------------------------------------
// The subscription is bounded and re-armed each active minute, so it lapses on its own if the
// minute handler ever stops running.
PBL_TEST(activity_algorithm_kraepelin, hrm_subscription_is_bounded) {
  prv_feed_step_activities(5, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);

  // The window has to outlast the inactive-minute grace period, or an ongoing activity would
  // lose its subscription mid-walk
  pbl_test_assert(s_hrm_last_expire_s > 7 * PBL_SEC_PER_MIN);

  // Each further active minute re-arms it rather than subscribing again
  s_hrm_last_expire_s = 0;
  prv_feed_step_activities(6, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);
  pbl_test_assert(s_hrm_last_expire_s > 7 * PBL_SEC_PER_MIN);

  // An inactive minute does not
  s_hrm_last_expire_s = 0;
  prv_feed_step_activities(7, false, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);
  pbl_test_assert_eq(s_hrm_last_expire_s, 0);
}

// ---------------------------------------------------------------------------------------
// No subscription is taken when the user disabled HR during activities.
PBL_TEST(activity_algorithm_kraepelin, hrm_not_used_when_disabled) {
  s_hrm_activity_tracking_enabled = false;
  prv_feed_step_activities(5, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Default);
}

// ---------------------------------------------------------------------------------------
// Disabling HR during activities also applies to the one in progress.
PBL_TEST(activity_algorithm_kraepelin, hrm_released_when_disabled_during_activity) {
  prv_feed_step_activities(5, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);

  s_hrm_activity_tracking_enabled = false;
  prv_feed_step_activities(6, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Default);

  // And back
  s_hrm_activity_tracking_enabled = true;
  prv_feed_step_activities(7, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Walk);
}

// ---------------------------------------------------------------------------------------
// The HR algorithm follows the most intense activity sampling HR.
PBL_TEST(activity_algorithm_kraepelin, hrm_scene_follows_activities) {
  prv_feed_step_activities(5, true, 0, false);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Walk);

  prv_feed_step_activities(6, false, 3, true);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 2);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Run);

  prv_feed_step_activities(7, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Walk);
}

// ---------------------------------------------------------------------------------------
// The subscription must be released when activity tracking is disabled. Otherwise starting a
// workout leaves a subscription behind that keeps the sensor on.
PBL_TEST(activity_algorithm_kraepelin, hrm_released_when_tracking_disabled) {
  prv_feed_step_activities(5, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);

  // Starting a workout disables activity tracking while the walk is still in progress
  activity_algorithm_enable_activity_tracking(false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Default);
}

// ---------------------------------------------------------------------------------------
// A walk that restarts, e.g. after a time jump, does not inherit the subscription of the one it
// replaces.
PBL_TEST(activity_algorithm_kraepelin, hrm_released_when_activity_restarts) {
  prv_feed_step_activities(5, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 1);

  prv_feed_step_activities(1, true, 0, false);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);
  pbl_test_assert_eq(s_hrm_activity_scene, HRMActivityScene_Default);
}

// ---------------------------------------------------------------------------------------
// Deinit must release a subscription held by an activity in progress, the state holding it is
// freed.
PBL_TEST(activity_algorithm_kraepelin, hrm_released_on_deinit) {
  prv_feed_step_activities(5, true, 6, true);
  pbl_test_assert_eq(s_hrm_live_subscriptions, 2);

  activity_algorithm_deinit();
  pbl_test_assert_eq(s_hrm_live_subscriptions, 0);

  // For the cleanup
  activity_algorithm_init(&s_sample_rate);
}

// ---------------------------------------------------------------------------------------
// The van Hees classifier always gets the samples, but only decides when it is selected
PBL_TEST(activity_algorithm_kraepelin, sleep_algorithm) {
  const int k_num_minutes = 5;
  AlgMinuteDLSSample minute_data[k_num_minutes];
  prv_create_test_data(k_num_minutes, minute_data);

  s_vanhees_next_valid = true;
  s_vanhees_next_inactive = true;
  prv_feed_minute_data(k_num_minutes, minute_data, false /*simulate_bg_delays*/);
  pbl_test_assert_eq(s_vanhees_num_samples, k_num_minutes * s_sample_rate);
  pbl_test_assert_eq(s_kalg_num_verdict_updates, 0);

  s_sleep_algorithm = ActivitySleepAlgorithm_VanHees;
  prv_feed_minute_data(k_num_minutes, minute_data, false /*simulate_bg_delays*/);
  pbl_test_assert_eq(s_kalg_num_verdict_updates, k_num_minutes);
  pbl_test_assert(s_kalg_last_verdict);

  s_vanhees_next_inactive = false;
  prv_feed_minute_data(1, minute_data, false /*simulate_bg_delays*/);
  pbl_test_assert(!s_kalg_last_verdict);

  // Without enough history, the minute is not a sleep minute
  s_vanhees_next_inactive = true;
  s_vanhees_next_valid = false;
  prv_feed_minute_data(1, minute_data, false /*simulate_bg_delays*/);
  pbl_test_assert_eq(s_kalg_num_verdict_updates, k_num_minutes + 2);
  pbl_test_assert(!s_kalg_last_verdict);

  s_sleep_algorithm = ActivitySleepAlgorithm_Kraepelin;
  prv_feed_minute_data(k_num_minutes, minute_data, false /*simulate_bg_delays*/);
  pbl_test_assert_eq(s_kalg_num_verdict_updates, k_num_minutes + 2);
}
