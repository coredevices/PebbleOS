/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>

#include <pbl/kernel/timezone.h>
#include <pbl/util/size.h>

#include <applib/app_time32.h>
#include <pbl_test.h>
#include <pebble/applib/health_service_private.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/syscalls.h>

// Stubs

// Fakes
#include <pbl/util/testing.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <fake_pbl_std.h>
#include <fake_rtc.h>
#include <pebble/services/time.h>

bool sys_activity_is_initialized(void) {
  return true;
}

static HealthServiceState s_health_service;

// -----------------------------------
// PBL_T_STATIC functions from health_service.c
bool prv_calculate_time_range(time_t time_start, time_t time_end, HealthServiceTimeRange *range);

void prv_adjust_value_boundaries(HealthValue *values, size_t num_values,
                                 const HealthServiceTimeRange *range);

bool prv_activity_session_matches(const ActivitySession *session, HealthActivityMask mask,
                                  time_t time_start, time_t time_end);

int64_t prv_session_compare(const ActivitySession *a, const ActivitySession *b,
                            HealthIterationDirection direction);

void prv_health_event_handler(void *id, void *context);

// -----------------------------------
// Stubs
AppInstallId app_get_app_id(void) {
  return 1;
}

HealthServiceState *app_state_get_health_service_state(void) {
  return &s_health_service;
}

PebbleTask pebble_task_get_current(void) {
  return PebbleTask_App;
}

HealthServiceState *worker_state_get_health_service_state(void) {
  pbl_test_fail("should never be called");
  return nullptr;
}

// Health event the subscriber reads
static struct health_event s_health_event;
static int s_health_event_rv;
int sys_health_events_get(void *id, struct health_event *event) {
  if (s_health_event_rv == 0) {
    *event = s_health_event;
  }
  return s_health_event_rv;
}

// Call the process scheduled to itself
static pbl_work_call_fn_t s_scheduled_cb;
void sys_current_process_schedule_callback(pbl_work_call_fn_t async_cb, void *ctx) {
  s_scheduled_cb = async_cb;
}

HRMSessionRef sys_hrm_manager_get_app_subscription(AppInstallId app_id) {
  return HRM_INVALID_SESSION_REF;
}

static bool s_activity_prefs_heart_rate_enabled;
bool sys_activity_prefs_heart_rate_is_enabled(void) {
  return s_activity_prefs_heart_rate_enabled;
}

bool sys_hrm_manager_get_subscription_info(HRMSessionRef session, AppInstallId *app_id,
                                           uint32_t *update_interval_s, uint16_t *expire_s,
                                           HRMFeature *features) {
  return false;
}

typedef struct {
  struct {
    ActivityMetric metric;
    uint32_t history_len;
  } in;
  struct {
    HealthValue history[ACTIVITY_HISTORY_DAYS];
    bool result;
  } out;
} sys_activity_get_metric_values;

// Activity Metric Overrides
// Allows one to specify a return value for a specific metric
static struct {
  bool overridden;
  int32_t value;
} s_metric_overrides[ActivityMetricNumMetrics];

static bool prv_handle_override(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  if (!s_metric_overrides[metric].overridden) {
    return false;
  }
  pbl_test_assert_eq(1, history_len);
  *history = s_metric_overrides[metric].value;
  return true;
}

static void prv_override_metric(ActivityMetric metric, int32_t value) {
  s_metric_overrides[metric].value = value;
  s_metric_overrides[metric].overridden = true;
}
// End override code

static sys_activity_get_metric_values s_sys_activity_get_metric_values;

// mock that simply copies values from static vars and stores args for later inspection
bool sys_activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  pbl_test_assert(history_len <= PBL_ARRAY_SIZE(s_sys_activity_get_metric_values.out.history));

  s_sys_activity_get_metric_values.in.metric = metric;
  s_sys_activity_get_metric_values.in.history_len = history_len;

  // Check if this value is in our overrides. If it is return it and quit.
  if (prv_handle_override(metric, history_len, history)) {
    return true;
  }

  // yes, actual implementation can handle this
  if (history) {
    for (uint32_t i = 0; i < history_len; i++) {
      history[i] = s_sys_activity_get_metric_values.out.history[i];
    }
  }

  return s_sys_activity_get_metric_values.out.result;
}

static UnitsDistance s_units_distance_result;

UnitsDistance sys_shell_prefs_get_units_distance(void) {
  return s_units_distance_result;
}

typedef struct {
  struct {
    ActivitySession sessions[30];
    uint32_t num_sessions;
    bool result;
  } out;
} sys_activity_get_sessions_values;

static sys_activity_get_sessions_values s_sys_activity_get_sessions_values;

bool sys_activity_get_sessions(uint32_t *num_sessions, ActivitySession *sessions) {
  pbl_test_assert(num_sessions);
  pbl_test_assert(sessions);
  pbl_test_assert(s_sys_activity_get_sessions_values.out.num_sessions <=
                  PBL_ARRAY_SIZE(s_sys_activity_get_sessions_values.out.sessions));

  for (uint32_t i = 0;
       i < PBL_MIN(*num_sessions, s_sys_activity_get_sessions_values.out.num_sessions); i++) {
    sessions[i] = s_sys_activity_get_sessions_values.out.sessions[i];
  }

  *num_sessions = s_sys_activity_get_sessions_values.out.num_sessions;
  return s_sys_activity_get_sessions_values.out.result;
}

typedef struct {
  struct {
    uint16_t day_of_week;
  } in;
  struct {
    ActivityMetricAverages averages;
    bool result;
  } out;
} sys_activity_get_step_averages_values;

static sys_activity_get_step_averages_values s_sys_activity_get_step_averages_values_weekday;
static sys_activity_get_step_averages_values s_sys_activity_get_step_averages_values_weekend;

bool sys_activity_get_step_averages(enum pbl_weekday day_of_week,
                                    ActivityMetricAverages *averages) {
  pbl_test_assert(averages);
  if (day_of_week == PBL_SUNDAY || day_of_week == PBL_SATURDAY) {
    s_sys_activity_get_step_averages_values_weekend.in.day_of_week = day_of_week;
    memcpy(averages, &s_sys_activity_get_step_averages_values_weekend.out.averages,
           sizeof(*averages));
    return s_sys_activity_get_step_averages_values_weekend.out.result;
  } else {
    s_sys_activity_get_step_averages_values_weekday.in.day_of_week = day_of_week;
    memcpy(averages, &s_sys_activity_get_step_averages_values_weekday.out.averages,
           sizeof(*averages));
    return s_sys_activity_get_step_averages_values_weekday.out.result;
  }
}

typedef struct {
  HealthActivity activity;
  time_t time_start;
  time_t time_end;
  void *context;
} HealthActivityCBData;

static HealthActivityCBData s_prv_activity_cb__args[100];
static uint32_t s_prv_activity_cb__call_count;
static uint32_t s_prv_activity_cb__false_at_call_no = UINT32_MAX;

bool prv_activity_cb(HealthActivity activity, time_t time_start, time_t time_end, void *context) {
  s_prv_activity_cb__args[s_prv_activity_cb__call_count] = (HealthActivityCBData){
    .activity = activity,
    .time_start = time_start,
    .time_end = time_end,
    .context = context,
  };
  s_prv_activity_cb__call_count++;

  pbl_test_assert(s_prv_activity_cb__call_count <= s_prv_activity_cb__false_at_call_no);
  return s_prv_activity_cb__call_count < s_prv_activity_cb__false_at_call_no;
}

typedef struct {
  HealthMinuteData records[PBL_MIN_PER_DAY];
  uint32_t num_records;
  time_t utc_start;
  bool result;
  bool asserts;
} sys_activity_get_minute_history_out_values;

typedef struct {
  uint32_t num_records;
  time_t utc_start;
} sys_activity_get_minute_history_in_values;

typedef struct {
  // Each time sys_activity_get_minute_history is called, we return the next stage of data
  int stage;
  sys_activity_get_minute_history_in_values in[4];
  sys_activity_get_minute_history_out_values out[4];
} sys_activity_get_minute_history_values;

static sys_activity_get_minute_history_values s_sys_activity_get_minute_history_values;

bool sys_activity_get_minute_history(HealthMinuteData *minute_data, uint32_t *num_records,
                                     time_t *utc_start) {
  int stage = s_sys_activity_get_minute_history_values.stage++;
  pbl_test_assert(stage < PBL_ARRAY_SIZE(s_sys_activity_get_minute_history_values.out));
  sys_activity_get_minute_history_out_values *out =
      &s_sys_activity_get_minute_history_values.out[stage];

  pbl_test_assert(!out->asserts);
  pbl_test_assert(minute_data);
  pbl_test_assert(num_records);
  pbl_test_assert(utc_start);

  s_sys_activity_get_minute_history_values.in[stage].num_records = *num_records;
  s_sys_activity_get_minute_history_values.in[stage].utc_start = *utc_start;

  if (!out->result) {
    return false;
  }

  *num_records = PBL_MIN(out->num_records, *num_records);
  *utc_start = out->utc_start;
  for (uint32_t i = 0; i < *num_records; i++) {
    minute_data[i] = out->records[i];
  }

  return true;
}

static bool s_activity_sessions_ongoing[ActivitySessionTypeCount];

bool sys_activity_sessions_is_session_type_ongoing(ActivitySessionType type) {
  return s_activity_sessions_ongoing[type];
}

/////////////////////////////////////////

PBL_TEST_SETUP(health) {
  TimezoneInfo tz_info = {
    .tm_zone = "UTC",
    .tm_gmtoff = 0,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  s_health_service = (HealthServiceState){};
  s_health_event_rv = 0;
  s_scheduled_cb = nullptr;
  time_t utc_sec = 1451293942; // some constant time for this test
                               // Mon, 28 Dec 2015 09:12:22 GMT
                               // => 22+12*60+9*60*60 = 33142 seconds into this day
                               // =>   24*60*60-33142 = 53258 seconds remaining this day
  fake_rtc_init(100 /*initial_ticks*/, utc_sec);

  s_sys_activity_get_metric_values = (sys_activity_get_metric_values){
    .out.result = true,
    .in.metric = (ActivityMetric)-1,
  };

  memset(s_prv_activity_cb__args, 0, sizeof(s_prv_activity_cb__args));
  memset(s_metric_overrides, 0, sizeof(s_metric_overrides));
  s_prv_activity_cb__call_count = 0;
  s_prv_activity_cb__false_at_call_no = UINT32_MAX;

  s_sys_activity_get_minute_history_values = (sys_activity_get_minute_history_values){
    // as all these values need to be configured in the test, we assert per default
    .out[0].asserts = true,
  };

  s_activity_prefs_heart_rate_enabled = true;
}

PBL_TEST(health, sum_today_returns_0_on_failure) {
  s_sys_activity_get_metric_values.out.result = false;
  s_sys_activity_get_metric_values.out.history[0] = 456;
  HealthValue result = health_service_sum_today(HealthMetricStepCount);
  pbl_test_assert_eq(0, result);
}

PBL_TEST(health, sum_today) {
  s_sys_activity_get_metric_values.out.history[0] = 123;
  s_sys_activity_get_metric_values.out.history[1] = 456;
  HealthValue result = health_service_sum_today(HealthMetricStepCount);
  pbl_test_assert_eq(123, result);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.metric, ActivityMetricStepCount);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.history_len, ACTIVITY_HISTORY_DAYS);
}

#define pbl_test_assert_range_eq(a, b)                                                             \
  do {                                                                                             \
    HealthServiceTimeRange r_a = (a);                                                              \
    HealthServiceTimeRange r_b = (b);                                                              \
    bool success = memcmp(&r_a, &r_b, sizeof(r_a)) == 0;                                           \
    if (!success) {                                                                                \
      char error_msg[256] = {};                                                                    \
      snprintf(error_msg, sizeof(error_msg),                                                       \
               "HealthServiceInternalTimeRange equal\n"                                            \
               "    a: {last_day_idx:%d, num_days:%d, seconds_first_day:%d, seconds_last_day:%d, " \
               "seconds_total_last_day: %d}\n"                                                     \
               "    b: {last_day_idx:%d, num_days:%d, seconds_first_day:%d, seconds_last_day:%d,"  \
               "seconds_total_last_day: %d}\n",                                                    \
               (int)r_a.last_day_idx, (int)r_a.num_days, (int)r_a.seconds_first_day,               \
               (int)r_a.seconds_last_day, (int)r_a.seconds_total_last_day, (int)r_b.last_day_idx,  \
               (int)r_b.num_days, (int)r_b.seconds_first_day, (int)r_b.seconds_last_day,           \
               (int)r_b.seconds_total_last_day);                                                   \
      pbl_test_fail("%s", error_msg);                                                              \
    }                                                                                              \
  } while (0);

PBL_TEST(health, range_to_day_id) {
  const time_t now = pbl_realtime();

  bool result;
  HealthServiceTimeRange range;

  // today
  result = prv_calculate_time_range(time_util_get_midnight_of(now), now, &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = 0,
                                    .num_days = 1,
                                    .seconds_first_day = 33142,
                                    .seconds_last_day = 33142,
                                    .seconds_total_last_day = 33142,
                                  }));

  // yesterday
  result = prv_calculate_time_range(time_util_get_midnight_of(now - PBL_SEC_PER_DAY),
                                    time_util_get_midnight_of(now), &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = 1,
                                    .num_days = 1,
                                    .seconds_first_day = 86400,
                                    .seconds_last_day = 86400,
                                    .seconds_total_last_day = 86400,
                                  }));

  // some time yesterday + today
  result = prv_calculate_time_range(now - PBL_SEC_PER_DAY, now, &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = 0,
                                    .num_days = 2,
                                    .seconds_first_day = 53258,
                                    .seconds_last_day = 33142,
                                    .seconds_total_last_day = 33142,
                                  }));
}

PBL_TEST(health, range_to_day_id_respects_local_time) {
  const time_t now = pbl_realtime();

  bool result;
  HealthServiceTimeRange range;

  // some time yesterday + today - as if UTC == localtime
  result = prv_calculate_time_range(now - PBL_SEC_PER_DAY, now, &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = 0,
                                    .num_days = 2,
                                    .seconds_first_day = 53258,
                                    .seconds_last_day = 33142,
                                    .seconds_total_last_day = 33142,
                                  }));

  // shifted one hour
  time_t utc_to_local_delta = PBL_SEC_PER_HOUR;
  TimezoneInfo tz_info = {
    .tm_zone = "FOO",
    .tm_gmtoff = utc_to_local_delta,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  result = prv_calculate_time_range(now - PBL_SEC_PER_DAY, now, &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = 0,
                                    .num_days = 2,
                                    .seconds_first_day = 53258 - utc_to_local_delta,
                                    .seconds_last_day = 33142 + utc_to_local_delta,
                                    .seconds_total_last_day = 33142 + utc_to_local_delta,
                                  }));
}

PBL_TEST(health, range_to_day_id_rejects_invalid_values) {
  const time_t now = pbl_realtime();
  bool result;

  // check that we *can* return success
  result = prv_calculate_time_range(now - 10, now, nullptr);
  pbl_test_assert(result);

  // in the future
  result = prv_calculate_time_range(now + 10, now + 20, nullptr);
  pbl_test_assert(!result);

  // too far in the past
  result = prv_calculate_time_range(now - (ACTIVITY_HISTORY_DAYS + 10) * PBL_SEC_PER_DAY,
                                    now - (ACTIVITY_HISTORY_DAYS + 2) * PBL_SEC_PER_DAY, nullptr);
  pbl_test_assert(!result);

  // start after end
  result = prv_calculate_time_range(now - 100, now - 200, nullptr);
  pbl_test_assert(!result);
}

PBL_TEST(health, range_to_day_id_clamps_values) {
  const time_t now = pbl_realtime();
  bool result;
  HealthServiceTimeRange range;

  // clamps value that goes into the future
  result = prv_calculate_time_range(now - 10, now + 11, &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = 0,
                                    .num_days = 1,
                                    .seconds_first_day = 10,
                                    .seconds_last_day = 10,
                                    .seconds_total_last_day = 33142,
                                  }));

  // clamps value that goes into the future
  const time_t first_valid_time =
      time_util_get_midnight_of(now - (ACTIVITY_HISTORY_DAYS - 1) * PBL_SEC_PER_DAY);
  result = prv_calculate_time_range(first_valid_time - 12, first_valid_time + 13, &range);
  pbl_test_assert(result);
  pbl_test_assert_range_eq(range, ((HealthServiceTimeRange){
                                    .last_day_idx = ACTIVITY_HISTORY_DAYS - 1,
                                    .num_days = 1,
                                    .seconds_first_day = 13,
                                    .seconds_last_day = 13,
                                    .seconds_total_last_day = 86400,
                                  }));
}

PBL_TEST(health, sum_full_days) {
  // use values structured as binary mask so we can detect if we sum up currect days
  s_sys_activity_get_metric_values.out.history[0] = 1000;
  s_sys_activity_get_metric_values.out.history[1] = 2000;
  s_sys_activity_get_metric_values.out.history[2] = 4000;
  s_sys_activity_get_metric_values.out.history[3] = 8000;
  s_sys_activity_get_metric_values.out.history[4] = 16000;

  const time_t now = pbl_realtime();
  HealthValue result;
  // today until now
  result = health_service_sum(HealthMetricStepCount, time_util_get_midnight_of(now), now);
  pbl_test_assert_eq(result, 1000);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.history_len, ACTIVITY_HISTORY_DAYS);

  // today into future
  result = health_service_sum(HealthMetricStepCount, time_util_get_midnight_of(now), now + 12345);
  pbl_test_assert_eq(result, 1000);

  // yesterday
  result =
      health_service_sum(HealthMetricStepCount, time_util_get_midnight_of(now) - PBL_SEC_PER_DAY,
                         time_util_get_midnight_of(now));
  pbl_test_assert_eq(result, 2000);

  // yesterday and today
  result = health_service_sum(HealthMetricStepCount,
                              time_util_get_midnight_of(now) - PBL_SEC_PER_DAY, now);
  pbl_test_assert_eq(result, 1000 + 2000);
}

PBL_TEST(health, process_range) {
  HealthValue values[4] = {1000, 1000, 1000, 1000};
  HealthServiceTimeRange range = {
    .num_days = 3,
    .seconds_first_day = PBL_SEC_PER_DAY / 10,
    .seconds_last_day = PBL_SEC_PER_DAY / 5,
    .seconds_total_last_day = PBL_SEC_PER_DAY,
  };

  // make sure we treat first and last day correctly (last == idx 0)
  prv_adjust_value_boundaries(values, PBL_ARRAY_SIZE(values), &range);
  pbl_test_assert_eq(values[0], 1000 / 5);
  pbl_test_assert_eq(values[1], 1000);
  pbl_test_assert_eq(values[2], 1000 / 10);

  // ensure we look at seconds_total_last_day
  values[0] = 1000;
  values[2] = 1000;
  range.seconds_total_last_day = PBL_SEC_PER_DAY / 4;
  prv_adjust_value_boundaries(values, PBL_ARRAY_SIZE(values), &range);
  pbl_test_assert_eq(values[0], 4 * 1000 / 5);
  pbl_test_assert_eq(values[1], 1000);
  pbl_test_assert_eq(values[2], 1000 / 10);

  // ensure we don't calculate a single day multiple times
  values[0] = 1000;
  values[2] = 1000;
  range.num_days = 1;
  prv_adjust_value_boundaries(values, PBL_ARRAY_SIZE(values), &range);
  pbl_test_assert_eq(values[0], 4 * 1000 / 5);
  pbl_test_assert_eq(values[1], 1000);
  pbl_test_assert_eq(values[2], 1000);

  // ensure we can handle smaller array than range - nothing will be processed
  values[0] = 1000;
  range.num_days = 2;
  prv_adjust_value_boundaries(values, 1, &range);
  pbl_test_assert_eq(values[0], 1000);
  pbl_test_assert_eq(values[1], 1000);
  pbl_test_assert_eq(values[2], 1000);

  // ensure we can handle empty sets
  values[0] = 1000;
  prv_adjust_value_boundaries(values, 0, &range);
  pbl_test_assert_eq(values[0], 1000);
  pbl_test_assert_eq(values[1], 1000);
  pbl_test_assert_eq(values[2], 1000);

  // ensure we can handle empty ranges
  range.num_days = 0;
  prv_adjust_value_boundaries(values, PBL_ARRAY_SIZE(values), &range);
  pbl_test_assert_eq(values[0], 1000);
  pbl_test_assert_eq(values[1], 1000);
  pbl_test_assert_eq(values[2], 1000);

  // ensure we correctly handle the day index
  range = (HealthServiceTimeRange){
    .num_days = 3,
    .last_day_idx = 1,
    .seconds_first_day = PBL_SEC_PER_DAY / 10,
    .seconds_last_day = PBL_SEC_PER_DAY / 5,
    .seconds_total_last_day = PBL_SEC_PER_DAY,
  };
  prv_adjust_value_boundaries(values, PBL_ARRAY_SIZE(values), &range);
  pbl_test_assert_eq(values[0], 1000);
  pbl_test_assert_eq(values[1], 1000 / 5);
  pbl_test_assert_eq(values[2], 1000);
  pbl_test_assert_eq(values[3], 1000 / 10);
}

PBL_TEST(health, sum_fraction_days) {
  // use values structured as binary mask so we can detect if we sum up currect days
  s_sys_activity_get_metric_values.out.history[0] = 1000;
  s_sys_activity_get_metric_values.out.history[1] = 2000;
  s_sys_activity_get_metric_values.out.history[2] = 4000;
  s_sys_activity_get_metric_values.out.history[3] = 8000;
  s_sys_activity_get_metric_values.out.history[4] = 16000;

  const time_t now = pbl_realtime();
  HealthValue result;
  // 3/4 of yesterday
  result =
      health_service_sum(HealthMetricStepCount, time_util_get_midnight_of(now) - PBL_SEC_PER_DAY,
                         time_util_get_midnight_of(now) - PBL_SEC_PER_DAY / 4);
  pbl_test_assert_eq(result, 1500);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.history_len, ACTIVITY_HISTORY_DAYS);

  // 1/2 of today's captured seconds so far
  result = health_service_sum(HealthMetricStepCount, time_util_get_midnight_of(now),
                              (time_util_get_midnight_of(now) + now) / 2);
  pbl_test_assert_eq(result, 500);
}

PBL_TEST(health, cache) {
  pbl_test_assert_ptr_eq(s_health_service.cache, nullptr);
  health_service_events_subscribe(nullptr, nullptr);
  HealthServiceCache *const cache = s_health_service.cache;
  pbl_test_assert(cache != nullptr);

  // cache is preserved
  health_service_events_subscribe(nullptr, nullptr);
  pbl_test_assert_ptr_eq(s_health_service.cache, cache);

  health_service_events_unsubscribe();
  pbl_test_assert_ptr_eq(s_health_service.cache, nullptr);

  // multiple unsubscribe/empty cache doesn't cause a problem
  health_service_events_unsubscribe();
  pbl_test_assert_ptr_eq(s_health_service.cache, nullptr);
}

PBL_TEST(health, metric_accessible) {
  const time_t now = pbl_realtime();

  HealthServiceAccessibilityMask accessible;
  // all value in the future
  accessible = health_service_metric_accessible(HealthMetricStepCount, now + 10, now + 20);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskNotAvailable);

  // normal value is available
  accessible = health_service_metric_accessible(HealthMetricStepCount, now - 10, now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);

  // values that partly are in unsupported range are available
  accessible = health_service_metric_accessible(HealthMetricStepCount, now - 10, now + 20);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);

  // if all values are -1, data is not available
  s_sys_activity_get_metric_values.out.history[0] = -1;
  s_sys_activity_get_metric_values.out.history[1] = -1;
  accessible = health_service_metric_accessible(HealthMetricStepCount, now - PBL_SEC_PER_DAY, now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskNotAvailable);

  // if some values are >= 0, data is not available (day at idx 2)
  accessible =
      health_service_metric_accessible(HealthMetricStepCount, now - 2 * PBL_SEC_PER_DAY, now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);
}

PBL_TEST(health, metric_hr_accessible) {
  const time_t now = pbl_realtime();

  HealthServiceAccessibilityMask accessible;
  // all value in the future
  accessible = health_service_metric_accessible(HealthMetricHeartRateBPM, now + 10, now + 20);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskNotAvailable);

  // normal value is available
  accessible = health_service_metric_accessible(HealthMetricHeartRateBPM, now - 10, now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);

  // values that partly are in unsupported range are available
  accessible = health_service_metric_accessible(HealthMetricHeartRateBPM, now - 10, now + 20);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);

  // HR has a limit of two hours. Make sure if we are within that range it's available
  accessible =
      health_service_metric_accessible(HealthMetricHeartRateBPM, now - 2 * PBL_SEC_PER_HOUR, now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);
}

PBL_TEST(health, metric_hr_averaged_accessible) {
  const time_t now = pbl_realtime();

  typedef struct {
    const char *desc;
    struct {
      HealthMetric metric;
      time_t time_start;
      time_t time_end;
      HealthServiceTimeScope scope;
      bool hr_disabled;
    } in;
    struct {
      HealthServiceAccessibilityMask accessible;
    } out;
  } TestInputOutput;

  const TestInputOutput tests[] = {
    {.desc = "Valid time range with ScopeOnce",
     .in = {HealthMetricHeartRateBPM, now - 10, now, HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskAvailable}},
    {.desc = "Valid time range with ScopeWeekly",
     .in = {HealthMetricHeartRateBPM, now - 10, now, HealthServiceTimeScopeWeekly},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Valid time range with ScopeDailyWeekdayOrWeekend",
     .in = {HealthMetricHeartRateBPM, now - 10, now, HealthServiceTimeScopeDailyWeekdayOrWeekend},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Valid time range with ScopeDaily",
     .in = {HealthMetricHeartRateBPM, now - 10, now, HealthServiceTimeScopeDaily},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Invalid future time range with ScopeOnce",
     .in = {HealthMetricHeartRateBPM, now + 10, now + 20, HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskNotAvailable}},
    {.desc = "Time range that goes further back into history than BPM supports",
     .in = {HealthMetricHeartRateBPM, now - 3 * PBL_SEC_PER_HOUR, now, HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Time range that goes further back into history than BPM supports",
     .in =
         {HealthMetricHeartRateBPM, now - 3 * PBL_SEC_PER_HOUR, now - 1 * PBL_SEC_PER_HOUR,
          HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "HR Disabled. Return NoPermission",
     .in = {HealthMetricHeartRateBPM, now - 10, now, HealthServiceTimeScopeOnce, true},
     .out = {HealthServiceAccessibilityMaskNoPermission}},
  };

  // Run all the tests
  HealthServiceAccessibilityMask accessible;
  for (int i = 0; i < PBL_ARRAY_SIZE(tests); i++) {
    const TestInputOutput *test = &tests[i];
    s_activity_prefs_heart_rate_enabled = !test->in.hr_disabled;
    accessible = health_service_metric_averaged_accessible(test->in.metric, test->in.time_start,
                                                           test->in.time_end, test->in.scope);
    PBL_LOG_DBG("%s\nMetric: %d, start: %d, end: %d, Scope: %d", test->desc, (int)test->in.metric,
                (int)test->in.time_start, (int)test->in.time_end, (int)test->in.scope);
    pbl_test_assert_eq(accessible, tests[i].out.accessible);
  }
}

PBL_TEST(health, metric_hr_aggregate_averaged_accessible) {
  const time_t now = pbl_realtime();

  typedef struct {
    const char *desc;
    struct {
      HealthMetric metric;
      time_t time_start;
      time_t time_end;
      HealthAggregation aggregation;
      HealthServiceTimeScope scope;
      bool hr_disabled;
    } in;
    struct {
      HealthServiceAccessibilityMask accessible;
    } out;
  } TestInputOutput;

  const TestInputOutput tests[] = {
    {.desc = "Valid time range with ScopeDaily and Sum. Should be NotSupported",
     .in =
         {HealthMetricHeartRateBPM, now - 10, now, HealthAggregationSum,
          HealthServiceTimeScopeDaily},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Valid time range with ScopeDaily and Avg. Not available because Daily",
     .in =
         {HealthMetricHeartRateBPM, now - 10, now, HealthAggregationAvg,
          HealthServiceTimeScopeDaily},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Valid time range with ScopeOnce and Min. Available",
     .in =
         {HealthMetricHeartRateBPM, now - 10, now, HealthAggregationMin,
          HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskAvailable}},
    {.desc = "Valid time range with ScopeOnce and Max. Available",
     .in =
         {HealthMetricHeartRateBPM, now - 10, now, HealthAggregationMax,
          HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskAvailable}},
    {.desc = "Valid time range with ScopeDaily and Max. NotSupported",
     .in =
         {HealthMetricHeartRateBPM, now - 10, now, HealthAggregationMax,
          HealthServiceTimeScopeDaily},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "Invalid time range with ScopeOnce and Max. NotSupported",
     .in =
         {HealthMetricHeartRateBPM, now - 3 * PBL_SEC_PER_HOUR, now - 2 * PBL_SEC_PER_HOUR,
          HealthAggregationMax, HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
    {.desc = "HR Disabled. Return NoPermission",
     .in =
         {HealthMetricHeartRateBPM, now - 10, now, HealthAggregationMax, HealthServiceTimeScopeOnce,
          true},
     .out = {HealthServiceAccessibilityMaskNoPermission}},
    {.desc = "Time range that goes further back into history than BPM supports",
     .in =
         {HealthMetricHeartRateBPM, now - 3 * PBL_SEC_PER_HOUR, now - 1 * PBL_SEC_PER_HOUR,
          HealthAggregationAvg, HealthServiceTimeScopeOnce},
     .out = {HealthServiceAccessibilityMaskNotSupported}},
  };

  // Run all the tests
  HealthServiceAccessibilityMask accessible;
  for (int i = 0; i < PBL_ARRAY_SIZE(tests); i++) {
    const TestInputOutput *test = &tests[i];
    s_activity_prefs_heart_rate_enabled = !test->in.hr_disabled;
    accessible = health_service_metric_aggregate_averaged_accessible(
        test->in.metric, test->in.time_start, test->in.time_end, test->in.aggregation,
        test->in.scope);
    PBL_LOG_DBG("%s\nMetric: %d, start: %d, end: %d, Aggregation: %d, Scope: %d", test->desc,
                (int)test->in.metric, (int)test->in.time_start, (int)test->in.time_end,
                (int)test->in.aggregation, (int)test->in.scope);
    pbl_test_assert_eq(accessible, tests[i].out.accessible);
  }
}

PBL_TEST(health, sleep_session_matches) {
  const time_t now = pbl_realtime();
  ActivitySession session = {
    .type = ActivitySessionType_Sleep,
    .start_utc = now - (10 * PBL_SEC_PER_MIN),
    .length_min = 10,
  };
  bool (*fun)(const ActivitySession *, HealthActivityMask, time_t, time_t) =
      prv_activity_session_matches;

  // mask none matches nothing
  pbl_test_assert(!(fun(&session, HealthActivityNone, now - (10 * PBL_SEC_PER_MIN), now)));

  // mask restful doesn't match
  pbl_test_assert(!(fun(&session, HealthActivityRestfulSleep, now - (10 * PBL_SEC_PER_MIN), now)));

  // exact time range matches
  pbl_test_assert(fun(&session, HealthActivityMaskAll, now - (10 * PBL_SEC_PER_MIN), now));

  // too large time range matches
  pbl_test_assert(fun(&session, HealthActivityMaskAll, now - (20 * PBL_SEC_PER_MIN),
                      now + (10 * PBL_SEC_PER_MIN)));

  // range before doesn't match, even if it touches
  pbl_test_assert(!(fun(&session, HealthActivityMaskAll, now - (20 * PBL_SEC_PER_MIN),
                        now - (10 * PBL_SEC_PER_MIN))));

  // range after doesn't match, even if it touches
  pbl_test_assert(!(fun(&session, HealthActivityMaskAll, now, now + (10 * PBL_SEC_PER_MIN))));

  // range that starts before matches
  pbl_test_assert(fun(&session, HealthActivityMaskAll, now - (20 * PBL_SEC_PER_MIN),
                      now - (9 * PBL_SEC_PER_MIN)));

  // range that ends after matches
  pbl_test_assert(fun(&session, HealthActivityMaskAll, now - (1 * PBL_SEC_PER_MIN),
                      now + (10 * PBL_SEC_PER_MIN)));
}

PBL_TEST(health, any_activity_accessible) {
  const time_t now = pbl_realtime();
  HealthServiceAccessibilityMask accessible;

  // empty mask => not available
  accessible =
      health_service_any_activity_accessible(HealthActivityNone, now - (10 * PBL_SEC_PER_MIN), now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskNotAvailable);

  accessible = health_service_any_activity_accessible(HealthActivityMaskAll,
                                                      now - (10 * PBL_SEC_PER_MIN), now);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);

  // too far in the past
  accessible = health_service_any_activity_accessible(
      HealthActivityMaskAll, now - 10 * PBL_SEC_PER_DAY, now - 9 * PBL_SEC_PER_DAY);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskNotAvailable);

  // range far into to past and future
  accessible = health_service_any_activity_accessible(
      HealthActivityMaskAll, now - 10 * PBL_SEC_PER_DAY, now + 10 * PBL_SEC_PER_DAY);
  pbl_test_assert_eq(accessible, HealthServiceAccessibilityMaskAvailable);
}

PBL_TEST(health, activities_iterate) {
  const time_t now = pbl_realtime();

  // start from oldest to most-recent - this is more or less an arbitrary order
  s_sys_activity_get_sessions_values.out.sessions[6] = (ActivitySession){
    .type = ActivitySessionType_Open,
    .start_utc = now - (95 * PBL_SEC_PER_MIN),
    .length_min = 15, // end = -80
  };
  s_sys_activity_get_sessions_values.out.sessions[5] = (ActivitySession){
    .type = ActivitySessionType_Run,
    .start_utc = now - (80 * PBL_SEC_PER_MIN),
    .length_min = 15, // end = -65
  };
  s_sys_activity_get_sessions_values.out.sessions[4] = (ActivitySession){
    .type = ActivitySessionType_Walk,
    .start_utc = now - (65 * PBL_SEC_PER_MIN),
    .length_min = 15, // end = -50
  };
  s_sys_activity_get_sessions_values.out.sessions[3] = (ActivitySession){
    .type = ActivitySessionType_Sleep,
    .start_utc = now - (50 * PBL_SEC_PER_MIN),
    .length_min = 20, // end = -30
  };
  s_sys_activity_get_sessions_values.out.sessions[2] = (ActivitySession){
    .type = ActivitySessionType_RestfulSleep,
    .start_utc = now - (45 * PBL_SEC_PER_MIN),
    .length_min = 10, // end = -35
  };
  s_sys_activity_get_sessions_values.out.sessions[1] = (ActivitySession){
    .type = ActivitySessionType_Sleep,
    .start_utc = now - (20 * PBL_SEC_PER_MIN),
    .length_min = 10, // end = -10
  };
  s_sys_activity_get_sessions_values.out.sessions[0] = (ActivitySession){
    .type = ActivitySessionType_RestfulSleep,
    .start_utc = now - (18 * PBL_SEC_PER_MIN),
    .length_min = 5, // end = -13
  };
  // oldest to most-recent (looking at each session's start): 3, 2, 1, 0
  // most-recent to oldest (looking at each session's end): 1, 0, 3, 2

  const int num_restfulsleep_sessions = 2;
  const int num_run_sessions = 1;
  const int num_walk_sessions = 1;
  const int num_open_sessions = 1;

  // result from mocked sys_activity_get_sessions_values is still false
  health_service_activities_iterate(HealthActivityMaskAll, now - (100 * PBL_SEC_PER_MIN), now,
                                    HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(0, s_prv_activity_cb__call_count);

  s_sys_activity_get_sessions_values.out.result = true;
  // result from mocked sys_activity_get_sessions_values is still 0 sessions
  health_service_activities_iterate(HealthActivityMaskAll, now - (100 * PBL_SEC_PER_MIN), now,
                                    HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(0, s_prv_activity_cb__call_count);

  // respect mask for RestfulSleep
  s_prv_activity_cb__call_count = 0;
  s_sys_activity_get_sessions_values.out.num_sessions = 7;
  health_service_activities_iterate(HealthActivityRestfulSleep, now - (100 * PBL_SEC_PER_MIN), now,
                                    HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(num_restfulsleep_sessions, s_prv_activity_cb__call_count);
  pbl_test_assert_eq((bool)(s_prv_activity_cb__args[0].activity),
                     (bool)(HealthActivityRestfulSleep));

  // respect mask for Run/Walk
  s_prv_activity_cb__call_count = 0;
  s_sys_activity_get_sessions_values.out.num_sessions = 7;
  health_service_activities_iterate(
      HealthActivityRun | HealthActivityWalk | HealthActivityOpenWorkout,
      now - (100 * PBL_SEC_PER_MIN), now, HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(num_run_sessions + num_walk_sessions + num_open_sessions,
                     s_prv_activity_cb__call_count);
  pbl_test_assert_eq((bool)(s_prv_activity_cb__args[0].activity), (bool)(HealthActivityRun));

  // respect range
  s_prv_activity_cb__call_count = 0;
  s_sys_activity_get_sessions_values.out.num_sessions = 7;
  health_service_activities_iterate(HealthActivitySleep, now - (15 * PBL_SEC_PER_MIN), now,
                                    HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(1, s_prv_activity_cb__call_count);
  pbl_test_assert_eq((bool)(s_prv_activity_cb__args[0].activity), (bool)(HealthActivitySleep));

  // order direction past
  s_prv_activity_cb__call_count = 0;
  health_service_activities_iterate(HealthActivityMaskAll, now - (200 * PBL_SEC_PER_MIN), now,
                                    HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(7, s_prv_activity_cb__call_count);
  pbl_test_assert_eq(s_prv_activity_cb__args[0].time_start,
                     s_sys_activity_get_sessions_values.out.sessions[1].start_utc);
  pbl_test_assert_eq(s_prv_activity_cb__args[3].time_start,
                     s_sys_activity_get_sessions_values.out.sessions[2].start_utc);

  // order direction future
  s_prv_activity_cb__call_count = 0;
  health_service_activities_iterate(HealthActivityMaskAll, now - (200 * PBL_SEC_PER_MIN), now,
                                    HealthIterationDirectionFuture, prv_activity_cb, nullptr);
  pbl_test_assert_eq(7, s_prv_activity_cb__call_count);
  pbl_test_assert_eq(s_prv_activity_cb__args[0].time_start,
                     s_sys_activity_get_sessions_values.out.sessions[6].start_utc);
  pbl_test_assert_eq(s_prv_activity_cb__args[6].time_start,
                     s_sys_activity_get_sessions_values.out.sessions[0].start_utc);
}

PBL_TEST(health, peek_current_activities) {
  HealthActivityMask activities;
  activities = health_service_peek_current_activities();
  pbl_test_assert_eq(activities, HealthActivityNone);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.history_len, 1);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.metric, ActivityMetricSleepState);

  s_sys_activity_get_metric_values.out.history[0] = ActivitySleepStateLightSleep;
  activities = health_service_peek_current_activities();
  pbl_test_assert_eq(activities, HealthActivitySleep);

  s_sys_activity_get_metric_values.out.history[0] = ActivitySleepStateRestfulSleep;
  activities = health_service_peek_current_activities();
  pbl_test_assert_eq(activities, HealthActivitySleep | HealthActivityRestfulSleep);

  s_sys_activity_get_metric_values.out.history[0] = ActivitySleepStateAwake;
  s_activity_sessions_ongoing[ActivitySessionType_Run] = true;
  s_activity_sessions_ongoing[ActivitySessionType_Walk] = true;
  s_activity_sessions_ongoing[ActivitySessionType_Open] = true;
  activities = health_service_peek_current_activities();
  pbl_test_assert_eq(activities,
                     HealthActivityRun | HealthActivityWalk | HealthActivityOpenWorkout);
}

PBL_TEST(health, session_compare) {
  const time_t now = pbl_realtime();

  // both start at the same time
  pbl_test_assert(0 == prv_session_compare(&(ActivitySession){.start_utc = now, .length_min = 10},
                                           &(ActivitySession){.start_utc = now, .length_min = 5},
                                           HealthIterationDirectionFuture));

  // a starts earlier
  pbl_test_assert(0 >
                  prv_session_compare(
                      &(ActivitySession){.start_utc = now, .length_min = 10},
                      &(ActivitySession){.start_utc = now + (2 * PBL_SEC_PER_MIN), .length_min = 5},
                      HealthIterationDirectionFuture));

  // b starts earlier
  pbl_test_assert(0 <
                  prv_session_compare(
                      &(ActivitySession){.start_utc = now, .length_min = 10},
                      &(ActivitySession){.start_utc = now - (2 * PBL_SEC_PER_MIN), .length_min = 5},
                      HealthIterationDirectionFuture));

  // both end at the same time
  pbl_test_assert(0 ==
                  prv_session_compare(
                      &(ActivitySession){.start_utc = now, .length_min = 10},
                      &(ActivitySession){.start_utc = now + (5 * PBL_SEC_PER_MIN), .length_min = 5},
                      HealthIterationDirectionPast));

  // a ends later
  pbl_test_assert(0 >
                  prv_session_compare(
                      &(ActivitySession){.start_utc = now, .length_min = 10},
                      &(ActivitySession){.start_utc = now + (2 * PBL_SEC_PER_MIN), .length_min = 5},
                      HealthIterationDirectionPast));

  // b ends later
  pbl_test_assert(0 <
                  prv_session_compare(
                      &(ActivitySession){.start_utc = now, .length_min = 5},
                      &(ActivitySession){.start_utc = now + (2 * PBL_SEC_PER_MIN), .length_min = 5},
                      HealthIterationDirectionPast));
}

PBL_TEST(health, get_minute_history_edge_case_args) {
  const time_t now = pbl_realtime();

  HealthMinuteData data[5] = {};
  uint32_t written;

  // null pointer
  time_t time_start = now - 10 * 60 - 30;
  time_t time_end = now - 20;
  written =
      health_service_get_minute_history(nullptr, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(0, written);

  // empty boundary
  written = health_service_get_minute_history(data, 0, &time_start, &time_end);
  pbl_test_assert_eq(0, written);

  // empty start
  written = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), nullptr, &time_end);
  pbl_test_assert_eq(0, written);

  // empty end before start
  time_t early_end = time_start - 20 * PBL_SEC_PER_MIN;
  written = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &early_end);
  pbl_test_assert_eq(0, written);

  // empty end works just fine
  s_sys_activity_get_minute_history_values = (sys_activity_get_minute_history_values){
    .out[0] = {
      .num_records = 2,
      .result = true,
    },
  };
  written = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, nullptr);
  pbl_test_assert_eq(2, written);
}

PBL_TEST(health, get_minute_history) {
  const time_t now = pbl_realtime();

  HealthMinuteData data[5] = {};
  uint32_t written;
  s_sys_activity_get_minute_history_values = (sys_activity_get_minute_history_values){
    .out[0] = {
      .num_records = 3,
      .result = true,
      .utc_start = now - 10 * PBL_SEC_PER_MIN,
      .records = {
        {.is_invalid = false, .steps = 1},
        {.is_invalid = true, .steps = 2},
        {.is_invalid = false, .steps = 3},
      },
    },
  };

  // pass time that's not exactly on a boundary
  time_t time_start = now - 10 * PBL_SEC_PER_MIN - 30;
  time_t time_end = now - 20;
  written = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(3, written);
  pbl_test_assert_eq(now - 10 * PBL_SEC_PER_MIN, time_start);
  pbl_test_assert_eq(time_start + written * PBL_SEC_PER_MIN, time_end);
  pbl_test_assert_eq(1, data[0].steps);
  pbl_test_assert_eq(2, data[1].steps);
  pbl_test_assert_eq(3, data[2].steps);

  // if internal sys_activity returns false, no records were written
  s_sys_activity_get_minute_history_values.stage = 0;
  s_sys_activity_get_minute_history_values.out[0].result = false;
  written = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(0, written);
}

PBL_TEST(health, get_minute_history_leading_gap) {
  const time_t base = 100 * PBL_SEC_PER_MIN;
  const time_t first = base + 2 * PBL_SEC_PER_MIN;
  s_sys_activity_get_minute_history_values = (sys_activity_get_minute_history_values){
    .out[0] = {.result = true, .utc_start = first, .num_records = 3},
    .out[1] = {.result = true, .utc_start = first, .num_records = 2},
  };

  HealthMinuteData data[3];
  time_t start = base + 1;
  time_t end = first + 1;
  uint32_t count = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &start, &end);
  pbl_test_assert_eq(count, 1);
  pbl_test_assert_eq(start, first);
  pbl_test_assert_eq(end, first + PBL_SEC_PER_MIN);

  start = base + 59;
  end = first;
  count = health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &start, &end);
  pbl_test_assert_eq(count, 0);
}

PBL_TEST(health, get_minute_history_respects_time_end) {
  s_sys_activity_get_minute_history_values.stage = 0;
  s_sys_activity_get_minute_history_values.out[0].asserts = false;

  HealthMinuteData data[5] = {};

  // pass time that's not exactly on a boundary
  time_t time_start;
  time_t time_end;

  ////////////
  // start time on boundary
  const time_t time_on_boundary = (pbl_realtime() / 60 * 60) - 10 * 60;

  // respects time_end, 2.5 minutes => 3 records
  time_start = time_on_boundary;
  time_end = time_start + (5 * PBL_SEC_PER_MIN / 2);
  health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(3, s_sys_activity_get_minute_history_values.in[0].num_records);

  // respects time_end, 1 minute => 1 records
  s_sys_activity_get_minute_history_values.stage = 0;
  time_start = time_on_boundary;
  time_end = time_start + PBL_SEC_PER_MIN;
  health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(1, s_sys_activity_get_minute_history_values.in[0].num_records);

  // respects time_end == time_start => 0 records
  s_sys_activity_get_minute_history_values.stage = 0;
  time_start = time_on_boundary;
  time_end = time_start;
  health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(0, s_sys_activity_get_minute_history_values.in[0].num_records);

  ////////////
  // start time almost on the next minute
  s_sys_activity_get_minute_history_values.stage = 0;
  const time_t time_almost_next_minute = time_on_boundary + 59;
  // respects time_end, 2.5 minutes => 3 records
  time_start = time_almost_next_minute;
  time_end = time_start + (5 * PBL_SEC_PER_MIN / 2);
  health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(4, s_sys_activity_get_minute_history_values.in[0].num_records);

  // respects time_end, 1 minute => 1 records
  s_sys_activity_get_minute_history_values.stage = 0;
  time_start = time_almost_next_minute;
  time_end = time_start + PBL_SEC_PER_MIN;
  health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(2, s_sys_activity_get_minute_history_values.in[0].num_records);

  // respects time_end == time_start => 0 records
  s_sys_activity_get_minute_history_values.stage = 0;
  time_start = time_almost_next_minute;
  time_end = time_start;
  health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
  pbl_test_assert_eq(1, s_sys_activity_get_minute_history_values.in[0].num_records);

  // a far future or "never" time_end asks for all records
  const time_t far_ends[] = {
    time_on_boundary + (time_t)UINT32_MAX * PBL_SEC_PER_MIN + 30, INT64_MAX
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(far_ends); i++) {
    s_sys_activity_get_minute_history_values.stage = 0;
    time_start = time_on_boundary;
    time_end = far_ends[i];
    health_service_get_minute_history(data, PBL_ARRAY_SIZE(data), &time_start, &time_end);
    pbl_test_assert_eq(PBL_ARRAY_SIZE(data),
                       s_sys_activity_get_minute_history_values.in[0].num_records);
  }
}

PBL_TEST(health, get_yesterdays_sleep_activity) {
  HealthValue start_sec;
  HealthValue end_sec;
  // our mock setup doesn't provide configurations for multiple calls
  // as health_service_private_get_yesterdays_sleep_activity() calls the function twice, both
  // values will have the same value

  s_sys_activity_get_metric_values.out.history[0] = 123;
  bool success = health_service_private_get_yesterdays_sleep_activity(&start_sec, &end_sec);
  pbl_test_assert(success);
  pbl_test_assert_eq(123, start_sec);
  pbl_test_assert_eq(123, end_sec);
  pbl_test_assert_eq(1, s_sys_activity_get_metric_values.in.history_len);
  pbl_test_assert_eq(ActivityMetricSleepExitAtSeconds, s_sys_activity_get_metric_values.in.metric);
}

// Test that health_service_sum_averaged() returns the correct result when asked to get the
// average daily value of a metric
PBL_TEST(health, avg_full_days) {
  // Get the current time and day
  const time_t now = pbl_realtime();
  struct pbl_tm local_tm;
  pbl_localtime_r(&now, &local_tm);
  enum pbl_weekday day_in_week = local_tm.tm_wday;

  // ----------------------------------------
  // Let's fill in some known data for the daily totals and accumulate the totals and counts
  // for each day of the week.
  int day_totals[PBL_DAY_PER_WEEK] = {};
  int day_counts[PBL_DAY_PER_WEEK] = {};
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++, day_in_week--) {
    day_in_week = positive_modulo(day_in_week, PBL_DAY_PER_WEEK);
    s_sys_activity_get_metric_values.out.history[i] = 1000 + (i * 50);

    // Day 0 is not included in the stats
    if (i == 0) {
      continue;
    }

    // Increment totals for each day of the week
    day_totals[day_in_week] += s_sys_activity_get_metric_values.out.history[i];
    day_counts[day_in_week] += 1;
  }

  // ----------------------------------------
  // Compute expected values
  int exp_weekly = day_totals[local_tm.tm_wday] / day_counts[local_tm.tm_wday];

  int exp_daily = 0;
  int count = 0;
  for (int i = 0; i < PBL_DAY_PER_WEEK; i++) {
    exp_daily += day_totals[i];
    count += day_counts[i];
  }
  exp_daily /= count;

  int exp_weekend = (day_totals[PBL_SUNDAY] + day_totals[PBL_SATURDAY]) /
                    (day_counts[PBL_SUNDAY] + day_counts[PBL_SATURDAY]);

  int exp_weekday = 0;
  count = 0;
  for (int i = PBL_MONDAY; i <= PBL_FRIDAY; i++) {
    exp_weekday += day_totals[i];
    count += day_counts[i];
  }
  exp_weekday /= count;

  // ----------------------------------------
  // Compute each type of daily average using the API and compare to expected
  HealthValue result;
  result = health_service_sum_averaged(HealthMetricStepCount,
                                       time_util_get_midnight_of(now) - PBL_SEC_PER_DAY,
                                       time_util_get_midnight_of(now), HealthServiceTimeScopeDaily);
  pbl_test_assert_eq(result, exp_daily);

  // All of our tests set "now" to Mon, 28 Dec 2015 09:12:22 GMT, so yesterday was a Sunday
  result = health_service_sum_averaged(
      HealthMetricStepCount, time_util_get_midnight_of(now) - PBL_SEC_PER_DAY,
      time_util_get_midnight_of(now), HealthServiceTimeScopeDailyWeekdayOrWeekend);
  pbl_test_assert_eq(result, exp_weekend);

  // All of our tests set "now" to Mon, 28 Dec 2015 09:12:22 GMT, so today is a weekday
  result = health_service_sum_averaged(HealthMetricStepCount, time_util_get_midnight_of(now),
                                       time_util_get_midnight_of(now) + PBL_SEC_PER_DAY,
                                       HealthServiceTimeScopeDailyWeekdayOrWeekend);
  pbl_test_assert_eq(result, exp_weekday);

  // Average weekly value
  result = health_service_sum_averaged(HealthMetricStepCount, time_util_get_midnight_of(now),
                                       time_util_get_midnight_of(now) + PBL_SEC_PER_DAY,
                                       HealthServiceTimeScopeWeekly);
  pbl_test_assert_eq(result, exp_weekly);

  // Average weekly 48hr avg
  result = health_service_sum_averaged(HealthMetricStepCount, time_util_get_midnight_of(now),
                                       time_util_get_midnight_of(now) + 2 * PBL_SEC_PER_DAY,
                                       HealthServiceTimeScopeWeekly);
  pbl_test_assert_eq(result, 2 * exp_weekly);
}

// Return the sum of a bunch of step average chunks that cover the given time range. The time
// range is given in the minute offsets from midnight. This logic is written to produce the
// same results as implemented in health_data_steps_get_current_average() of health_data.c
// Once the Health app is updated to also use the Health API, we can change this logic freely.
static uint32_t prv_averages_sum(uint32_t minute_start_idx, uint32_t minute_end_idx,
                                 const ActivityMetricAverages *avgs) {
  pbl_test_assert(minute_start_idx < PBL_MIN_PER_DAY);
  pbl_test_assert(minute_end_idx < PBL_MIN_PER_DAY);

  const int k_minutes_per_step_avg = PBL_MIN_PER_DAY / ACTIVITY_NUM_METRIC_AVERAGES;
  uint32_t chunk_start_idx = minute_start_idx / k_minutes_per_step_avg;
  uint32_t chunk_end_idx = minute_end_idx / k_minutes_per_step_avg;
  uint32_t sum = 0;
  for (int i = chunk_start_idx; i < chunk_end_idx; i++) {
    sum += avgs->average[i];
  }
  return sum;
}

// Test that health_service_sum_averaged() returns the correct result when asked to get the
// intraday average of a metric.
PBL_TEST(health, avg_partial_days) {
  // Get the current time and day
  const time_t now = pbl_realtime();
  struct pbl_tm local_tm;
  pbl_localtime_r(&now, &local_tm);
  enum pbl_weekday day_in_week = local_tm.tm_wday;

  // Our _initialize should set us to Monday, 9am UTC
  pbl_test_assert_eq(day_in_week, PBL_MONDAY);

  // ----------------------------------
  // Let's fill in known data for the 15-minute step averages
  s_sys_activity_get_step_averages_values_weekday = (sys_activity_get_step_averages_values){
    .out.result = true,
  };
  s_sys_activity_get_step_averages_values_weekend = (sys_activity_get_step_averages_values){
    .out.result = true,
  };

  for (int i = 0;
       i < PBL_ARRAY_SIZE(s_sys_activity_get_step_averages_values_weekday.out.averages.average);
       i++) {
    s_sys_activity_get_step_averages_values_weekday.out.averages.average[i] = i * 10;
    s_sys_activity_get_step_averages_values_weekend.out.averages.average[i] = i * 5;
  }

  // Let's fill in daily totals that will be used when 15-minute averages are not available
  // (i.e. for metrics other than step averages)
  const int k_daily_total = 960;
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++, day_in_week--) {
    s_sys_activity_get_metric_values.out.history[i] = k_daily_total;
  }

  // ---
  // Compute weekday step average from midnight to 9am. This should use the 15-minute
  // step averages that we stuffed in.
  uint32_t exp_value = prv_averages_sum(
      0, 9 * PBL_MIN_PER_HOUR, &s_sys_activity_get_step_averages_values_weekday.out.averages);

  time_t start_of_today = time_start_of_today();
  HealthValue value = health_service_sum_averaged(HealthMetricStepCount, start_of_today,
                                                  start_of_today + (9 * PBL_SEC_PER_HOUR),
                                                  HealthServiceTimeScopeDailyWeekdayOrWeekend);
  pbl_test_assert_eq(value, exp_value);

  // ---
  // Compute weekday HealthMetricActiveSeconds from midnight to 9am. This should use the daily
  // totals since we don't have 15-minute averages maintained for this metric
  exp_value = (k_daily_total * 9 * PBL_MIN_PER_HOUR) / PBL_MIN_PER_DAY;

  start_of_today = time_start_of_today();
  value = health_service_sum_averaged(HealthMetricActiveSeconds, start_of_today,
                                      start_of_today + (9 * PBL_SEC_PER_HOUR),
                                      HealthServiceTimeScopeDailyWeekdayOrWeekend);
  pbl_test_assert_eq(value, exp_value);

  // ---
  // Compute weekend step average from 4am to 9am. This should use the 15-minute
  // step averages that we stuffed in.
  exp_value = prv_averages_sum(4 * PBL_MIN_PER_HOUR, 9 * PBL_MIN_PER_HOUR,
                               &s_sys_activity_get_step_averages_values_weekend.out.averages);

  // Since "today" is Monday, going back 24 hours puts us on a weekend
  time_t start_time = time_start_of_today() - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);
  value = health_service_sum_averaged(HealthMetricStepCount, start_time,
                                      start_time + (5 * PBL_SEC_PER_HOUR),
                                      HealthServiceTimeScopeDailyWeekdayOrWeekend);
  pbl_test_assert_eq(value, exp_value);

  // ---
  // Compute weekend HealthMetricActiveSeconds average from 4am to 9am. This should use the
  // daily totals since we don't have 15-minute averages maintained for this metric
  exp_value = (k_daily_total * 5 * PBL_MIN_PER_HOUR) / PBL_MIN_PER_DAY;

  // Since "today" is Monday, going back 24 hours puts us on a weekend
  value = health_service_sum_averaged(HealthMetricActiveSeconds, start_time,
                                      start_time + (5 * PBL_SEC_PER_HOUR),
                                      HealthServiceTimeScopeDailyWeekdayOrWeekend);
  pbl_test_assert_eq(value, exp_value);

  // ---
  // Compute daily step average from midnight to 9am. This should use the 15-minute
  // step averages that we stuffed in.
  exp_value = 5 * prv_averages_sum(0, 9 * PBL_MIN_PER_HOUR,
                                   &s_sys_activity_get_step_averages_values_weekday.out.averages);
  exp_value += 2 * prv_averages_sum(0, 9 * PBL_MIN_PER_HOUR,
                                    &s_sys_activity_get_step_averages_values_weekend.out.averages);
  exp_value /= 7;

  start_of_today = time_start_of_today();
  value = health_service_sum_averaged(HealthMetricStepCount, start_of_today,
                                      start_of_today + (9 * PBL_SEC_PER_HOUR),
                                      HealthServiceTimeScopeDaily);
  pbl_test_assert_eq(value, exp_value);
}

PBL_TEST(health, get_measurement_system_for_display) {
  MeasurementSystem actual =
      health_service_get_measurement_system_for_display(HealthMetricSleepSeconds);
  pbl_test_assert_eq(actual, MeasurementSystemUnknown);

  s_units_distance_result = UnitsDistance_Miles;
  actual = health_service_get_measurement_system_for_display(HealthMetricWalkedDistanceMeters);
  pbl_test_assert_eq(actual, MeasurementSystemImperial);

  s_units_distance_result = UnitsDistance_KM;
  actual = health_service_get_measurement_system_for_display(HealthMetricWalkedDistanceMeters);
  pbl_test_assert_eq(actual, MeasurementSystemMetric);
}

PBL_TEST(health, peek_current_value) {
  const time_t now_utc = pbl_realtime();

  // Set the return value to a valid time (Less than HS_MAX_AGE_HR_SAMPLE from the current time)
  prv_override_metric(ActivityMetricHeartRateFilteredUpdatedTimeUTC, now_utc);

  s_sys_activity_get_metric_values.out.history[0] = 123;
  s_sys_activity_get_metric_values.out.history[1] = 456;
  HealthValue result = health_service_peek_current_value(HealthMetricHeartRateBPM);
  pbl_test_assert_eq(123, result);
  const ActivityMetric IN_METRIC = ActivityMetricHeartRateFilteredBPM;
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.metric, IN_METRIC);
  pbl_test_assert_eq(s_sys_activity_get_metric_values.in.history_len, 1);

  // This is the equivalent to `peek_value` with HeartRateBPM. Make sure it is equal.
  result = health_service_aggregate_averaged(HealthMetricHeartRateBPM, now_utc, now_utc,
                                             HealthAggregationAvg, HealthServiceTimeScopeOnce);
  pbl_test_assert_eq(123, result);

  // This is the equivalent to `peek_value` with HeartRateBPM. Make sure it is equal.
  result = health_service_aggregate_averaged(HealthMetricHeartRateBPM, now_utc - 60, now_utc - 60,
                                             HealthAggregationAvg, HealthServiceTimeScopeOnce);
  pbl_test_assert_eq(123, result);

  // The function call is the equivalent to `peek_value` with HeartRateBPM except for the
  // time stamps, make sure it returns 0 because we haven't filled in that data)
  result = health_service_aggregate_averaged(HealthMetricHeartRateBPM, now_utc - 61, now_utc - 61,
                                             HealthAggregationAvg, HealthServiceTimeScopeOnce);
  pbl_test_assert_eq(0, result);

  // Set the return value to an invalid time (More than HS_MAX_AGE_HR_SAMPLE from the current time)
  prv_override_metric(ActivityMetricHeartRateFilteredUpdatedTimeUTC,
                      pbl_realtime() - 20 * PBL_SEC_PER_MIN);
  result = health_service_peek_current_value(HealthMetricHeartRateBPM);
  pbl_test_assert_eq(0, result);

  // Asking for a cumulative metric should return error (0)
  result = health_service_peek_current_value(HealthMetricStepCount);
  pbl_test_assert_eq(0, result);
}

static void prv_update_stats(HealthServiceStats *stats, HealthValue value) {
  stats->sum += value;
  stats->min = PBL_MIN(value, stats->min);
  stats->max = PBL_MAX(value, stats->max);
  stats->count++;
  stats->avg = stats->sum / stats->count;
}

// Test that health_service_aggregate_averaged() returns the correct result when asked to get the
// aggregates of rate metrics (like heart rate). For these metrics, only min, max, and avg are
// valid aggregation functions. The sum function is only applicable to cumulative metrics and is
// tested above in test_health__sum_full_days().

// DISABLED because the firmware doesn't actually store daily history of HRM values.
void DISABLED_test_health__min_max_avg_full_days(void) {
  // Get the current time and day
  const time_t now = pbl_realtime();
  const time_t yesterday_utc = now - PBL_SEC_PER_DAY;

  struct pbl_tm local_tm;
  pbl_localtime_r(&now, &local_tm);
  enum pbl_weekday todays_day_in_week = local_tm.tm_wday;

  pbl_localtime_r(&yesterday_utc, &local_tm);
  enum pbl_weekday yesterday_day_in_week = local_tm.tm_wday;
  bool yesterday_was_weekend =
      (yesterday_day_in_week == PBL_SUNDAY) || (yesterday_day_in_week == PBL_SATURDAY);

  PBL_LOG_DBG("yesterday day in week: %d", yesterday_day_in_week);

  // ----------------------------------------
  // Let's fill in some known data for the daily totals and accumulate the stats
  HealthServiceStats weekly_stats = {
    .min = INT32_MAX,
    .max = INT32_MIN,
  };
  HealthServiceStats daily_stats = {
    .min = INT32_MAX,
    .max = INT32_MIN,
  };
  HealthServiceStats weekday_stats = {
    .min = INT32_MAX,
    .max = INT32_MIN,
  };
  HealthServiceStats weekend_stats = {
    .min = INT32_MAX,
    .max = INT32_MIN,
  };
  HealthServiceStats yesterday_stats = {
    .min = INT32_MAX,
    .max = INT32_MIN,
  };

  enum pbl_weekday day_in_week = todays_day_in_week;
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++, day_in_week--) {
    day_in_week = positive_modulo(day_in_week, PBL_DAY_PER_WEEK);
    HealthValue value = 1000 + (i * 50);
    s_sys_activity_get_metric_values.out.history[i] = value;

    PBL_LOG_DBG("Day #%d, day_of_week: %d, value: %" PRIi32 " ", i, day_in_week, value);
    // Day 0 is not included in the stats
    if (i == 0) {
      continue;
    }

    // Store if this is yesterday
    if (i == 1) {
      yesterday_stats = (HealthServiceStats){
        .max = value,
        .min = value,
        .avg = value,
        .sum = value,
        .count = 1,
      };
    }

    // Update stats
    if (day_in_week == yesterday_day_in_week) {
      prv_update_stats(&weekly_stats, value);
      PBL_LOG_DBG("Updating weekly stats with %" PRIi32 ": sum: %" PRIi32
                  ", "
                  "avg: %" PRIi32 " ",
                  value, weekly_stats.sum, weekly_stats.avg);
    }
    if (day_in_week == PBL_SUNDAY || day_in_week == PBL_SATURDAY) {
      prv_update_stats(&weekend_stats, value);
    } else {
      prv_update_stats(&weekday_stats, value);
    }
    prv_update_stats(&daily_stats, value);
  }

  // ----------------------------------------
  // Compute each combination of agg/stat and compare to expected
  for (HealthAggregation agg = HealthAggregationSum; agg <= HealthAggregationMax; agg++) {
    for (HealthServiceTimeScope scope = HealthServiceTimeScopeOnce;
         scope <= HealthServiceTimeScopeDaily; scope++) {
      // Figure out the expected value
      HealthServiceStats *stats = nullptr;
      char *scope_str;
      switch (scope) {
        case HealthServiceTimeScopeOnce:
          stats = &yesterday_stats;
          scope_str = "once";
          break;
        case HealthServiceTimeScopeWeekly:
          stats = &weekly_stats;
          scope_str = "weekly";
          break;
        case HealthServiceTimeScopeDailyWeekdayOrWeekend:
          stats = yesterday_was_weekend ? &weekend_stats : &weekday_stats;
          scope_str = "weekday/weekend";
          break;
        case HealthServiceTimeScopeDaily:
          stats = &daily_stats;
          scope_str = "daily";
          break;
      }

      HealthValue exp_value = 0;
      char *agg_str;
      switch (agg) {
        case HealthAggregationSum:
          exp_value = 0; // error case
          agg_str = "sum";
          break;
        case HealthAggregationAvg:
          exp_value = stats->avg;
          agg_str = "avg";
          break;
        case HealthAggregationMin:
          exp_value = stats->min;
          agg_str = "min";
          break;
        case HealthAggregationMax:
          exp_value = stats->max;
          agg_str = "max";
          break;
      }

      // Get the value. Since we are computing min, max, avg and we only store 1 value per day
      // in our history, passing in a time range less than a day should produce the same result
      // as passing in a full day
      time_t time_start = time_util_get_midnight_of(now) - PBL_SEC_PER_DAY;
      time_t time_end = time_start + 12 * PBL_SEC_PER_HOUR; // partial day

      // Heart rate should return error if asked for min/max with scope since we can't
      // compute that.
      if (scope != HealthServiceTimeScopeOnce &&
          (agg == HealthAggregationMax || agg == HealthAggregationMin)) {
        exp_value = 0;
      }

      HealthValue result;
      result = health_service_aggregate_averaged(HealthMetricHeartRateBPM, time_start, time_end,
                                                 agg, scope);
      PBL_LOG_INFO("Testing %-16s %-16s exp_value: %5" PRIi32
                   ", act_value: "
                   "%5" PRIi32 " ",
                   scope_str, agg_str, exp_value, result);

      if (scope != HealthServiceTimeScopeOnce) {
        // Only test scoped results. Non-scoped results for heart rate are computed using
        // minute data and verified in the test_health__heart_rate_scope_once()
        pbl_test_assert_eq(result, exp_value);
      }
    }
  }
}

// --------------------------------------------------------------------------------------
// Test calls to compute heart rate stats with scope once. This ends up being implemented using
// the minute history
PBL_TEST(health, heart_rate_scope_once) {
  const time_t now = pbl_realtime();

  const time_t time_start = now - 2 * PBL_SEC_PER_HOUR;
  const time_t time_end = now;

  // ----------------------------------------------------------------
  // Put in our minute history
  HealthServiceCache *cache = nullptr;
  unsigned num_minutes_per_call = PBL_ARRAY_SIZE(cache->minute_data);
  s_sys_activity_get_minute_history_values = (sys_activity_get_minute_history_values){
    .out[0] =
        {
          .num_records = num_minutes_per_call,
          .result = true,
          .utc_start = time_start,
        },
    .out[1] = {
      .num_records = num_minutes_per_call,
      .result = true,
      .utc_start = time_start,
    },
  };
  int32_t min_value = INT32_MAX;
  int32_t max_value = INT32_MIN;
  int32_t sum = 0;
  int32_t count = 0;
  uint8_t value = 50;
  for (unsigned i = 0; i < num_minutes_per_call; i++) {
    min_value = PBL_MIN(min_value, value);
    max_value = PBL_MAX(max_value, value);
    sum += value;
    count++;
    s_sys_activity_get_minute_history_values.out[0].records[i].heart_rate_bpm = value;
    value++;
    if (value > 200) {
      value = 50;
    }
  }
  for (unsigned i = 0; i < num_minutes_per_call; i++) {
    min_value = PBL_MIN(min_value, value);
    max_value = PBL_MAX(max_value, value);
    sum += value;
    count++;
    s_sys_activity_get_minute_history_values.out[1].records[i].heart_rate_bpm = value;
    value++;
    if (value > 200) {
      value = 50;
    }
  }
  int32_t avg_value = PBL_DIV_ROUND_CLOSEST(sum, count);

  // Test each aggregation
  for (HealthAggregation agg = HealthAggregationAvg; agg <= HealthAggregationMax; agg++) {
    s_sys_activity_get_minute_history_values.stage = 0;
    if (agg == HealthAggregationMin) {
      PBL_LOG_DBG("foo");
    }
    HealthValue result = health_service_aggregate_averaged(
        HealthMetricHeartRateBPM, time_start, time_end, agg, HealthServiceTimeScopeOnce);

    pbl_test_assert_eq(s_sys_activity_get_minute_history_values.in[0].utc_start, time_start);
    pbl_test_assert_eq(s_sys_activity_get_minute_history_values.in[0].num_records,
                       num_minutes_per_call);
    pbl_test_assert_eq(s_sys_activity_get_minute_history_values.in[1].utc_start,
                       time_start + PBL_SEC_PER_HOUR);
    pbl_test_assert_eq(s_sys_activity_get_minute_history_values.in[1].num_records,
                       num_minutes_per_call);

    if (agg == HealthAggregationAvg) {
      pbl_test_assert_eq(result, avg_value);
    } else if (agg == HealthAggregationMin) {
      pbl_test_assert_eq(result, min_value);
    } else if (agg == HealthAggregationMax) {
      pbl_test_assert_eq(result, max_value);
    } else {
      pbl_test_assert(false);
    }
  }
}

// --------------------------------------------------------------------------------------
int s_metric_alert_count;
static int s_significant_update_count;
static int s_movement_update_count;
static void prv_test_event_handler(HealthEventType event, void *context) {
  if (event == HealthEventMetricAlert) {
    s_metric_alert_count++;
  } else if (event == HealthEventSignificantUpdate) {
    s_significant_update_count++;
  } else if (event == HealthEventMovementUpdate) {
    s_movement_update_count++;
  }
}

// --------------------------------------------------------------------------------------
// Test the health metric alert generation
PBL_TEST(health, metric_alert_generation) {
  health_service_events_subscribe(prv_test_event_handler, nullptr);
  s_sys_activity_get_metric_values.out.result = true;

  s_health_event = (struct health_event){
    .type = HealthEventHeartRateUpdate,
  };

  // Process some events with various heart rates, should not get an alert
  s_metric_alert_count = 0;
  for (int i = 50; i < 60; i++) {
    s_sys_activity_get_metric_values.out.history[0] = i;
    prv_health_event_handler(nullptr, nullptr);
  }
  // Should not get any metric alerts because none registered
  pbl_test_assert_eq(s_metric_alert_count, 0);

  // Create an alert for heart rate 65
  HealthMetricAlert *alert = health_service_register_metric_alert(HealthMetricHeartRateBPM, 65);
  for (int i = 60; i < 70; i++) {
    s_sys_activity_get_metric_values.out.history[0] = i;
    prv_health_event_handler(nullptr, nullptr);
  }
  // One alert on the way up
  pbl_test_assert_eq(s_metric_alert_count, 1);

  for (int i = 70; i >= 60; i--) {
    s_sys_activity_get_metric_values.out.history[0] = i;
    s_health_event = (struct health_event){
      .type = HealthEventHeartRateUpdate,
    };
    prv_health_event_handler(nullptr, nullptr);
  }
  // One alert on the way down
  pbl_test_assert_eq(s_metric_alert_count, 2);

  // Remove the alert
  s_metric_alert_count = 0;
  health_service_cancel_metric_alert(alert);
  for (int i = 60; i < 70; i++) {
    s_sys_activity_get_metric_values.out.history[0] = i;
    prv_health_event_handler(nullptr, nullptr);
  }
  // Should not get an alert
  pbl_test_assert_eq(s_metric_alert_count, 0);
}

// --------------------------------------------------------------------------------------
// Test the health metric alert registration
PBL_TEST(health, metric_alert_registration) {
  health_service_events_subscribe(prv_test_event_handler, nullptr);

  time_t now = pbl_realtime();
  HealthServiceAccessibilityMask accessible = health_service_metric_aggregate_averaged_accessible(
      HealthMetricHeartRateBPM, now, now, HealthAggregationAvg, HealthServiceTimeScopeOnce);
  pbl_test_assert(accessible & HealthServiceAccessibilityMaskAvailable);

  // Create an alert for heart rate
  HealthMetricAlert *alert = health_service_register_metric_alert(HealthMetricHeartRateBPM, 65);
  pbl_test_assert(alert != nullptr);

  // If we try to register another for heart rate, it should fail
  HealthMetricAlert *fail_alert =
      health_service_register_metric_alert(HealthMetricHeartRateBPM, 65);
  pbl_test_assert(fail_alert == nullptr);

  // Cancel the original
  health_service_cancel_metric_alert(alert);

  // Should be able to register another now
  alert = health_service_register_metric_alert(HealthMetricHeartRateBPM, 65);
  pbl_test_assert(alert != nullptr);
}

// --------------------------------------------------------------------------------------
// Subscribing gets the subscriber, and only it, a significant update
PBL_TEST(health, subscribe_schedules_significant_update) {
  s_significant_update_count = 0;
  health_service_events_subscribe(prv_test_event_handler, nullptr);
  pbl_test_assert(s_scheduled_cb != nullptr);
  pbl_test_assert_eq(s_significant_update_count, 0);

  s_scheduled_cb(nullptr);
  pbl_test_assert_eq(s_significant_update_count, 1);

  // Nothing is delivered once unsubscribed
  health_service_events_unsubscribe();
  s_scheduled_cb(nullptr);
  pbl_test_assert_eq(s_significant_update_count, 1);
}

// --------------------------------------------------------------------------------------
// An event overwritten before it was read is a significant update
PBL_TEST(health, overwritten_event_is_significant_update) {
  health_service_events_subscribe(prv_test_event_handler, nullptr);
  s_significant_update_count = 0;
  s_movement_update_count = 0;
  s_health_event = (struct health_event){
    .type = HealthEventMovementUpdate,
  };

  prv_health_event_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_movement_update_count, 1);
  pbl_test_assert_eq(s_significant_update_count, 0);

  s_health_event_rv = -ENOENT;
  prv_health_event_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_movement_update_count, 1);
  pbl_test_assert_eq(s_significant_update_count, 1);
}

// --------------------------------------------------------------------------------------
// Without health permission no event is delivered
PBL_TEST(health, no_permission_gets_no_event) {
  health_service_events_subscribe(prv_test_event_handler, nullptr);
  s_significant_update_count = 0;
  s_movement_update_count = 0;
  s_health_event = (struct health_event){
    .type = HealthEventMovementUpdate,
  };

  s_health_event_rv = -EPERM;
  prv_health_event_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_movement_update_count, 0);
  pbl_test_assert_eq(s_significant_update_count, 0);
}

static int s_spo2_event_count;
static void prv_spo2_event_handler(HealthEventType event, void *context) {
  if (event == HealthEventSpO2Update) {
    s_spo2_event_count++;
  }
}

// --------------------------------------------------------------------------------------
// An SpO2 event caches the reading, and the peek returns it until the next event. Before
// any event the peek reads 0, "no reading", so apps need no separate sentinel value.
PBL_TEST(health, spo2_peek) {
  // Before any reading the peek reports no reading: 0.
  pbl_test_assert_eq(health_service_peek_spo2_percent(), 0);

  health_service_events_subscribe(prv_spo2_event_handler, nullptr);
  s_spo2_event_count = 0;

  // An SpO2 update is forwarded to the subscriber and cached for the peek.
  s_health_event = (struct health_event){
    .type = HealthEventSpO2Update,
    .data.spo2_update = {
      .percent = 97,
    },
  };
  prv_health_event_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_spo2_event_count, 1);
  pbl_test_assert_eq(health_service_peek_spo2_percent(), 97);

  // A later reading replaces the cached one rather than accumulating.
  s_health_event.data.spo2_update.percent = 94;
  prv_health_event_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_spo2_event_count, 2);
  pbl_test_assert_eq(health_service_peek_spo2_percent(), 94);

  // An unrelated health event leaves the cached reading alone.
  s_health_event.type = HealthEventSignificantUpdate;
  prv_health_event_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_spo2_event_count, 2);
  pbl_test_assert_eq(health_service_peek_spo2_percent(), 94);

  health_service_events_unsubscribe();
}

static uint32_t s_prv_activity_cb32__call_count;
static pbl_time32_t s_prv_activity_cb32__start;
static pbl_time32_t s_prv_activity_cb32__end;

static bool prv_activity_cb32(HealthActivity activity, pbl_time32_t time_start,
                              pbl_time32_t time_end, void *context) {
  s_prv_activity_cb32__call_count++;
  s_prv_activity_cb32__start = time_start;
  s_prv_activity_cb32__end = time_end;
  return true;
}

PBL_TEST(health, activities_iterate_time32) {
  const time_t now = pbl_realtime();
  s_sys_activity_get_sessions_values.out.result = true;
  s_sys_activity_get_sessions_values.out.num_sessions = 1;
  s_sys_activity_get_sessions_values.out.sessions[0] = (ActivitySession){
    .type = ActivitySessionType_Walk,
    .start_utc = now - 30 * PBL_SEC_PER_MIN,
    .length_min = 20,
  };

  health_service_activities_iterate_time32(
      HealthActivityMaskAll, pbl_time_to_time32(now - 100 * PBL_SEC_PER_MIN),
      pbl_time_to_time32(now), HealthIterationDirectionPast, prv_activity_cb32, nullptr);
  pbl_test_assert_eq(s_prv_activity_cb32__call_count, 1);
  pbl_test_assert_eq(s_prv_activity_cb32__start, now - 30 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_prv_activity_cb32__end, now - 10 * PBL_SEC_PER_MIN);

  // The 64-bit callback sees the same session.
  s_prv_activity_cb__call_count = 0;
  health_service_activities_iterate(HealthActivityMaskAll, now - 100 * PBL_SEC_PER_MIN, now,
                                    HealthIterationDirectionPast, prv_activity_cb, nullptr);
  pbl_test_assert_eq(s_prv_activity_cb__call_count, 1);
  pbl_test_assert(s_prv_activity_cb__args[0].time_start == now - 30 * PBL_SEC_PER_MIN);
}

PBL_TEST(health, get_minute_history_time32_writes_32_bits) {
  const time_t now = pbl_realtime();
  s_sys_activity_get_minute_history_values = (sys_activity_get_minute_history_values){
    .out[0] = {
      .num_records = 2,
      .utc_start = now - 5 * PBL_SEC_PER_MIN,
      .result = true,
    },
  };

  HealthMinuteData data[5] = {};
  struct {
    pbl_time32_t start;
    uint32_t guard_start;
    pbl_time32_t end;
    uint32_t guard_end;
  } t = {
    .start = pbl_time_to_time32(now - 6 * PBL_SEC_PER_MIN),
    .guard_start = 0xdeadbeef,
    .end = pbl_time_to_time32(now),
    .guard_end = 0xdeadbeef,
  };
  const uint32_t written =
      health_service_get_minute_history_time32(data, PBL_ARRAY_SIZE(data), &t.start, &t.end);
  pbl_test_assert_eq(written, 2);
  pbl_test_assert(s_sys_activity_get_minute_history_values.in[0].utc_start ==
                  now - 6 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(t.start, now - 5 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(t.end, now - 3 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(t.guard_start, 0xdeadbeef);
  pbl_test_assert_eq(t.guard_end, 0xdeadbeef);
}

PBL_TEST(health, sum_time32_matches_sum) {
  const time_t now = pbl_realtime();
  const time_t start = now - 2 * PBL_SEC_PER_HOUR;
  pbl_test_assert_eq(health_service_sum_time32(HealthMetricStepCount, pbl_time_to_time32(start),
                                               pbl_time_to_time32(now)),
                     health_service_sum(HealthMetricStepCount, start, now));
}
