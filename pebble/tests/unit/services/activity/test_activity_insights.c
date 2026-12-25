/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>

#include <pbl_test.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_algorithm.h>
#include <pebble/services/activity/activity_insights.h>
#include <pebble/services/activity/activity_private.h>
#include <pebble/services/activity/hr_util.h>
#include <pebble/services/activity/insights_settings.h>
#include <pebble/services/blob_db/api.h>

// Stubs
#include <pbl/util/size.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <pebble/services/time.h>
#include <services/activity/activity_insights_private.h>

bool activity_is_initialized(void) {
  return true;
}

// Fakes
#include <fake_kernel_services_notifications.h>
#include <fake_pbl_malloc.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>

// We start time out at 5pm on Jan 1, 2015 for all of these tests
static struct pbl_tm s_init_time_tm = {
  // Thursday, Jan 1, 2015, 10:00am
  .tm_hour = 10,
  .tm_mday = 1,
  .tm_mon = 0,
  .tm_year = 115
};

#define ACTIVE_MINUTES 2
#define AVERAGE_STEPS  1000
#define HIGH_STEPS     2000

#define MAX_ACTIVITY_SESSIONS 24

extern const char *prv_get_sleep_summary_fmt(int32_t sleep_total_seconds,
                                             int32_t sleep_average_seconds, int variant,
                                             ActivityInsightsStyle style);
extern const char *prv_get_sleep_pin_body(int32_t sleep_total_seconds,
                                          int32_t sleep_average_seconds,
                                          ActivityInsightsStyle style);
extern void prv_calculate_metric_history_stats(ActivityMetric metric,
                                               ActivityInsightMetricHistoryStats *stats);

// =========================================================================================
// Activity stubs / fakes
typedef struct StaticData {
  ActivityScalarStore steps_per_minute;
  int32_t metric_history[ActivityMetricNumMetrics][ACTIVITY_HISTORY_DAYS];

  // Enough room for 3 days worth of sessions
  ActivitySession activity_sessions[3 * MAX_ACTIVITY_SESSIONS];
  uint32_t num_sessions;

  // Heart rate reported for every stored minute, 0 for no readings
  uint8_t minute_heart_rate_bpm;

  int pins_added;
  int pins_removed;
  int notifs_shown;
  time_t last_pin_timestamp;
  time_t last_notif_timestamp;
} StaticData;
static StaticData s_data = {};

static uint16_t s_activity_summary_minute = ACTIVITY_DEFAULT_SUMMARY_MINUTE;

uint16_t activity_prefs_get_activity_summary_minute(void) {
  return s_activity_summary_minute;
}

bool activity_prefs_activity_insights_are_enabled(void) {
  return true;
}

bool activity_prefs_sleep_insights_are_enabled(void) {
  return true;
}

bool activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  memcpy(history, &s_data.metric_history[metric], history_len * sizeof(int32_t));
  return true;
}

// Update the sleep metrics based on the current set of sleep sessions for today
static void prv_update_sleep_metrics(void) {
  ActivitySession activity_sessions[MAX_ACTIVITY_SESSIONS];
  uint32_t num_sessions = MAX_ACTIVITY_SESSIONS;

  activity_get_sessions(&num_sessions, activity_sessions);
  uint32_t total_seconds = 0;
  time_t sleep_enter_utc = -1;
  time_t sleep_exit_utc = -1;
  for (uint32_t i = 0; i < num_sessions; i++) {
    time_t exit_utc =
        activity_sessions[i].start_utc + activity_sessions[i].length_min * PBL_SEC_PER_MIN;
    if (activity_sessions[i].type == ActivitySessionType_Sleep) {
      if (sleep_enter_utc == -1) {
        sleep_enter_utc = activity_sessions[i].start_utc;
      }
      if (sleep_exit_utc == -1 || exit_utc > sleep_exit_utc) {
        sleep_exit_utc = exit_utc;
      }
    }
    total_seconds += activity_sessions[i].length_min * PBL_SEC_PER_MIN;
  }

  s_data.metric_history[ActivityMetricSleepEnterAtSeconds][0] =
      time_util_get_minute_of_day(sleep_enter_utc) * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepExitAtSeconds][0] =
      time_util_get_minute_of_day(sleep_exit_utc) * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = total_seconds;
}

time_t activity_sessions_prv_get_sleep_window_start_utc(time_t now_utc) {
  time_t start_of_today_utc = time_util_get_midnight_of(now_utc);
  int minute_of_day = time_util_get_minute_of_day(now_utc);
  int last_sleep_second_of_day = ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY * PBL_SEC_PER_MIN;

  if (minute_of_day < ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY) {
    return start_of_today_utc - (PBL_SEC_PER_DAY - last_sleep_second_of_day);
  }
  return start_of_today_utc + last_sleep_second_of_day;
}

void activity_sessions_prv_get_sleep_bounds_utc(time_t now_utc, time_t *enter_utc,
                                                time_t *exit_utc) {
  ActivitySession activity_sessions[MAX_ACTIVITY_SESSIONS];
  uint32_t num_sessions = MAX_ACTIVITY_SESSIONS;

  activity_get_sessions(&num_sessions, activity_sessions);
  *enter_utc = 0;
  *exit_utc = 0;
  for (uint32_t i = 0; i < num_sessions; i++) {
    if (activity_sessions[i].type != ActivitySessionType_Sleep) {
      continue;
    }
    if (*enter_utc == 0) {
      *enter_utc = activity_sessions[i].start_utc;
    }
    time_t session_exit_utc =
        activity_sessions[i].start_utc + activity_sessions[i].length_min * PBL_SEC_PER_MIN;
    if (*exit_utc == 0 || session_exit_utc > *exit_utc) {
      *exit_utc = session_exit_utc;
    }
  }
}

// Appends a new sleep session to the sleep sessions array and increments the current SleepExit and
// SleepTotal metrics accordingly
void prv_add_sleep_or_nap_session(ActivitySessionType session_type, double offset_hours,
                                  double length_hours) {
  int32_t offset_sec = offset_hours * PBL_SEC_PER_HOUR;
  uint32_t length_min = length_hours * PBL_MIN_PER_HOUR;
  uint32_t length_sec = length_hours * PBL_SEC_PER_HOUR;

  int prev = s_data.num_sessions - 1;

  time_t midnight = time_util_get_midnight_of(pbl_realtime());
  time_t previous_exit_utc;
  if (s_data.num_sessions > 0) {
    previous_exit_utc = s_data.activity_sessions[prev].start_utc +
                        (s_data.activity_sessions[prev].length_min * PBL_SEC_PER_MIN);
  } else {
    previous_exit_utc = midnight;
  }

  time_t start_utc = previous_exit_utc + offset_sec;
  if (start_utc > pbl_realtime()) {
    printf("now_utc: %ld, start_utc: %ld\n", pbl_realtime(), start_utc);
  }
  pbl_test_assert(start_utc <= pbl_realtime());
  if (start_utc + length_sec > pbl_realtime()) {
    printf("now_utc: %ld, end_utc: %ld\n", pbl_realtime(), start_utc + length_sec);
  }
  pbl_test_assert(start_utc + length_sec <= pbl_realtime());
  s_data.activity_sessions[s_data.num_sessions++] = (ActivitySession){
    .type = session_type,
    .length_min = length_min,
    .start_utc = start_utc,
  };

  // Update 'current' metrics
  prv_update_sleep_metrics();
}

// Appends a new sleep session to the sleep sessions array and increments the current SleepExit and
// SleepTotal metrics accordingly
void prv_add_sleep_session(double offset_hours, double length_hours) {
  prv_add_sleep_or_nap_session(ActivitySessionType_Sleep, offset_hours, length_hours);
}

// Appends a new nap session to the sleep sessions array and increments the current SleepExit and
// SleepTotal metrics accordingly
void prv_add_nap_session(double offset_hours, double length_hours) {
  prv_add_sleep_or_nap_session(ActivitySessionType_Nap, offset_hours, length_hours);
}

void prv_add_walk_session(double offset_hours, double length_hours) {
  const uint32_t length_min = length_hours * PBL_MIN_PER_HOUR;

  s_data.activity_sessions[s_data.num_sessions++] = (ActivitySession){
    .type = ActivitySessionType_Walk,
    .length_min = length_min,
    .start_utc = pbl_realtime(),
    .step_data = {
      .steps = length_min * 60,
      .active_kcalories = length_min * 2,
      .resting_kcalories = length_min / 10,
      .distance_meters = (length_min * 1000) / 30,
    },
  };
}

bool activity_get_sessions(uint32_t *session_entries, ActivitySession *sessions) {
  // Only return the sleep sessions that belong to "today"
  time_t start_of_today_utc = time_util_get_midnight_of(pbl_realtime());
  int last_sleep_second_of_day = ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY * PBL_SEC_PER_MIN;
  time_t sleep_earliest_end_utc = start_of_today_utc - (PBL_SEC_PER_DAY - last_sleep_second_of_day);

  uint32_t num_sessions_returned = 0;
  for (uint32_t i = 0; i < s_data.num_sessions; i++) {
    if (num_sessions_returned >= *session_entries) {
      // No more room
      break;
    }
    time_t session_end = s_data.activity_sessions[i].start_utc +
                         s_data.activity_sessions[i].length_min * PBL_SEC_PER_MIN;
    if (session_end >= sleep_earliest_end_utc) {
      // This session should be included in today's sessions
      sessions[num_sessions_returned++] = s_data.activity_sessions[i];
    }
  }
  *session_entries = num_sessions_returned;
  return true;
}

struct pbl_settings_file *activity_private_settings_open(void) {
  static struct pbl_settings_file file;
  pbl_test_assert_ok(
      pbl_settings_open(&file, ACTIVITY_SETTINGS_FILE_NAME, ACTIVITY_SETTINGS_FILE_LEN));
  return &file;
}

void activity_private_settings_close(struct pbl_settings_file *file) {
  pbl_settings_close(file);
}

bool activity_get_step_averages(enum pbl_weekday day_of_week, ActivityMetricAverages *averages) {
  return false;
}

static time_t s_activation_time = 0;
time_t activity_prefs_get_activation_time(void) {
  return s_activation_time;
}

static void prv_set_activation_time(time_t activation_time) {
  s_activation_time = activation_time;
}

static uint32_t s_activity_activation_delay_insight_bitmask = 0;
bool activity_prefs_has_activation_delay_insight_fired(ActivationDelayInsightType type) {
  return (s_activity_activation_delay_insight_bitmask & (1 << type));
}

void activity_prefs_set_activation_delay_insight_fired(ActivationDelayInsightType type) {
  s_activity_activation_delay_insight_bitmask |= (1 << type);
}

static int s_health_app_opened_version = 0;

uint8_t activity_prefs_get_health_app_opened_version(void) {
  return s_health_app_opened_version;
}

bool activity_algorithm_get_minute_heart_rate(uint8_t *heart_rate_bpm, uint32_t num_minutes,
                                              time_t utc_start) {
  memset(heart_rate_bpm, s_data.minute_heart_rate_bpm, num_minutes);
  // Leave a gap, as when the sensor has no lock
  heart_rate_bpm[0] = 0;
  return true;
}

HRZone hr_util_get_hr_zone(int bpm) {
  return (bpm >= 160) ? HRZone_Zone2 : (bpm >= 140) ? HRZone_Zone1 : HRZone_Zone0;
}

ActivityScalarStore activity_metrics_prv_steps_per_minute(void) {
  return s_data.steps_per_minute;
}

// =========================================================================================
// Timeline item stubs
// We keep the headings/paragraphs of the most recently built timeline item so tests can assert
// on the metrics a notification reports. The strings are copied out here because the insight
// code frees its StringLists right after the notification is pushed.
#define MAX_CAPTURED_METRICS 10

static TimelineItem s_item = {};
static char s_captured_headings[MAX_CAPTURED_METRICS][32];
static char s_captured_values[MAX_CAPTURED_METRICS][32];
static uint32_t s_num_captured_metrics;

TimelineItem *timeline_item_create_with_attributes(time_t timestamp, uint16_t duration,
                                                   TimelineItemType type, LayoutId layout,
                                                   AttributeList *attr_list,
                                                   TimelineItemActionGroup *action_group) {
  s_item.header.timestamp = timestamp;
  uuid_generate(&s_item.header.id);

  s_num_captured_metrics = 0;
  if (attr_list) {
    struct pbl_string_list *headings = attribute_get_string_list(attr_list, AttributeIdHeadings);
    struct pbl_string_list *values = attribute_get_string_list(attr_list, AttributeIdParagraphs);
    const size_t num_metrics = pbl_string_list_count(headings);
    for (size_t i = 0; i < num_metrics && i < MAX_CAPTURED_METRICS; i++) {
      const char *heading = pbl_string_list_get_at(headings, i);
      const char *value = pbl_string_list_get_at(values, i);
      strncpy(s_captured_headings[i], heading ? heading : "", sizeof(s_captured_headings[i]) - 1);
      s_captured_headings[i][sizeof(s_captured_headings[i]) - 1] = '\0';
      strncpy(s_captured_values[i], value ? value : "", sizeof(s_captured_values[i]) - 1);
      s_captured_values[i][sizeof(s_captured_values[i]) - 1] = '\0';
      s_num_captured_metrics++;
    }
  }

  return &s_item;
}

// Returns the value reported for the given heading, or -1 if the heading was not present.
static int prv_get_notification_metric(const char *heading) {
  for (uint32_t i = 0; i < s_num_captured_metrics; i++) {
    if (strcmp(s_captured_headings[i], heading) == 0) {
      return atoi(s_captured_values[i]);
    }
  }
  return -1;
}

void timeline_item_destroy(TimelineItem *item) {
  return;
}

// =========================================================================================
// Timeline stubs
static Uuid s_last_timeline_id;
bool timeline_add(TimelineItem *item) {
  s_last_timeline_id = item->header.id;
  s_data.last_pin_timestamp = item->header.timestamp;
  s_data.pins_added++;
  return true;
}

bool timeline_remove(Uuid *id) {
  s_data.pins_removed++;
  return true;
}

static bool s_timeline_exists = true;

bool timeline_exists(Uuid *id) {
  return s_timeline_exists;
}

static struct pbl_wire_subscriber *s_blobdb_subscription;
static struct blob_db_change s_blobdb_change;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  if (subscriber->chan == &blob_db_chan) {
    s_blobdb_subscription = subscriber;
  }
}

bool blob_db_get_change(void *data, struct blob_db_change *change) {
  pbl_test_assert_ptr_eq(data, &s_blobdb_change);
  *change = s_blobdb_change;
  change->event.key = change->key;
  return true;
}

static void prv_blobdb_change(BlobDBId db_id, BlobDBEventType type, const Uuid *key) {
  s_blobdb_change = (struct blob_db_change){
    .event = {.db_id = db_id, .type = type, .key_len = sizeof(*key)},
  };
  memcpy(s_blobdb_change.key, key, sizeof(*key));
  s_blobdb_subscription->fn(&s_blobdb_change, s_blobdb_subscription->context);
}

// =========================================================================================
// Notification stubs
void notification_storage_store(TimelineItem *notification) {
  s_data.last_notif_timestamp = notification->header.timestamp;
  s_data.notifs_shown++;
}

// Helpers
static void prv_set_time(const struct pbl_tm *input) {
  struct pbl_tm time_tm = *input;
  time_t utc_sec = pbl_mktime(&time_tm);
  pbl_realtime_set(utc_sec);

  s_activity_activation_delay_insight_bitmask = 0;
  s_activation_time = 0;
  s_activity_activation_delay_insight_bitmask = 0;
}

// Closing the settings file reloads the cached settings
static void prv_write_insight_settings(const char *name, const ActivityInsightSettings *settings) {
  struct pbl_settings_file file;
  // As insights_settings.c opens it
  pbl_test_assert_ok(pbl_settings_open(&file, "/insights", 4096));
  pbl_test_assert_ok(pbl_settings_set(&file, name, strlen(name), settings, sizeof(*settings)));
  pbl_settings_close(&file);
  fake_sys_work_callbacks_invoke_pending();
}

// =============================================================================================
// Start of unit tests
PBL_TEST_SETUP(activity_insights) {
  prv_set_time(&s_init_time_tm);
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");

  fake_kernel_services_notifications_reset();
  s_activation_time = 0;
  s_health_app_opened_version = 0;

  s_data = (StaticData){};
  s_activity_summary_minute = ACTIVITY_DEFAULT_SUMMARY_MINUTE;
  s_timeline_exists = true;
  s_blobdb_subscription = nullptr;
}

// ---------------------------------------------------------------------------------------
PBL_TEST_TEARDOWN(activity_insights) {
  fake_sys_work_callbacks_cleanup();
}

// ---------------------------------------------------------------------------------------
// Test that we correctly calculate the statistics (# days of history, median, etc)
PBL_TEST(activity_insights, calculate_metric_history_stats) {
  // Construct history
  static const int32_t complete_history[ACTIVITY_HISTORY_DAYS] = {
    1234, // This value is ignored since it's loaded in as the current value
    6233, 4277, 9857, 4737, 6540, 719, 9917, 7019, 6347, 4704, 5050, 8370, 4200, 8284, 6664,
    9177, 9734, 2330, 3951, 1568, 871, 776,  8751, 987,  7813, 772,  5079, 7438, 428
  };
  memcpy(&s_data.metric_history[ActivityMetricStepCount], complete_history,
         sizeof(complete_history));

  ActivityInsightMetricHistoryStats stats;
  prv_calculate_metric_history_stats(ActivityMetricStepCount, &stats);
  pbl_test_assert_eq(stats.median, 5079);
  pbl_test_assert_eq(stats.total_days, 29);
  pbl_test_assert_eq(stats.consecutive_days, 29);

  // Test sparse history
  static const int32_t sparse_history[ACTIVITY_HISTORY_DAYS] = {
    1234, // This value is ignored since it's loaded in as the current day
    6233, 4277, 9857, 0,    6540, 719, 0, 0,    0, 0,    0,   0, 0,    0,  6664,
    9177, 0,    2330, 3951, 1568, 871, 0, 8751, 0, 7813, 772, 0, 7438, 428
  };
  memcpy(&s_data.metric_history[ActivityMetricStepCount], sparse_history, sizeof(sparse_history));
  prv_calculate_metric_history_stats(ActivityMetricStepCount, &stats);
  pbl_test_assert_eq(stats.median, 4277);
  pbl_test_assert_eq(stats.total_days, 16);
  pbl_test_assert_eq(stats.consecutive_days, 3);
}

// ---------------------------------------------------------------------------------------
// Test that the sleep reward triggers when it should, and doesn't trigger when it shouldn't
PBL_TEST(activity_insights, sleep_reward) {
  // Use reasonable insight settings
  const ActivityScalarStore AVERAGE_SLEEP = 5 * PBL_MIN_PER_HOUR;
  const ActivityScalarStore GOOD_SLEEP = 8 * PBL_MIN_PER_HOUR;

  static const int32_t sleep_history[ACTIVITY_HISTORY_DAYS] = {
    GOOD_SLEEP, // This is 'today'
    GOOD_SLEEP, // User has had good sleep for past 3 nights
    GOOD_SLEEP,    GOOD_SLEEP,
    AVERAGE_SLEEP, // Average sleep to make sure our median is fairly low
    AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP,
    AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP
  };
  memcpy(&s_data.metric_history[ActivityMetricSleepTotalSeconds], sleep_history,
         sizeof(sleep_history));

  activity_insights_init(pbl_realtime());

  // Make sure we don't trigger while still asleep
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateLightSleep;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // Make sure we don't trigger as soon as we're awake
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 1 * PBL_SEC_PER_HOUR;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // Make sure we do not trigger, the insights are disabled
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 2 * PBL_SEC_PER_HOUR;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // Advance the clock some and make sure we still don't get notifications
  for (int i = 0; i < 100; ++i) {
    pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_MIN);
    activity_insights_process_sleep_data(pbl_realtime());
    pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
  }

  //  // These tests only make sense if the insights are enabled
  //  // Now we shouldn't see another notification for the next 6 days
  //  for (int i = 0; i < 6; ++i) {
  //    pbl_realtime_set(pbl_realtime() + SECONDS_PER_DAY);
  //    activity_insights_recalculate_stats();
  //    activity_insights_process_sleep_data(pbl_realtime());
  //    pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  //  }
  //
  //  pbl_realtime_set(pbl_realtime() + SECONDS_PER_DAY);
  //  activity_insights_recalculate_stats();
  //  activity_insights_process_sleep_data(pbl_realtime());
  //  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);
  //
  //  // Make sure we don't trigger if we didn't get enough sleep
  //  pbl_realtime_set(pbl_realtime() + 7 * SECONDS_PER_DAY);
  //  activity_insights_recalculate_stats();
  //  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = AVERAGE_SLEEP;
  //  activity_insights_process_sleep_data(pbl_realtime());
  //  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);
  //
  //  // Fall back asleep, make sure we get the reward
  //  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateLightSleep;
  //  activity_insights_process_sleep_data(pbl_realtime());
  //  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  //  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = GOOD_SLEEP;
  //  activity_insights_process_sleep_data(pbl_realtime());
  //  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 3);
  //
  //  // Make sure setting enable to false actually disables things
  //  pbl_realtime_set(pbl_realtime() + 7 * SECONDS_PER_DAY);
  //  activity_insights_recalculate_stats();
  //  ActivityInsightSettings disabled_sleep;
  //  activity_insights_settings_read(ACTIVITY_INSIGHTS_SETTINGS_SLEEP_REWARD, &disabled_sleep);
  //  disabled_sleep.enabled = false,
  //  pbl_settings_set(NULL, /* fake settings file don't care */
  //                    ACTIVITY_INSIGHTS_SETTINGS_SLEEP_REWARD,
  //                    strlen(ACTIVITY_INSIGHTS_SETTINGS_SLEEP_REWARD), &disabled_sleep,
  //                    sizeof(disabled_sleep));
  //  pfs_watch_cb(NULL); // Update the settings cache
  //  activity_insights_process_sleep_data(pbl_realtime());
  //  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 3);
}

static void prv_minute_update(int iterations) {
  for (; iterations > 0; --iterations) {
    pbl_realtime_set(pbl_realtime() + PBL_SEC_PER_MIN);
    activity_insights_process_minute_data(pbl_realtime());
  }
}

// ---------------------------------------------------------------------------------------
void prv_set_step_history_avg() {
  // History with low median
  static const int32_t step_history[ACTIVITY_HISTORY_DAYS] = {
    AVERAGE_STEPS, // This is 'today'
    AVERAGE_STEPS, AVERAGE_STEPS, AVERAGE_STEPS, AVERAGE_STEPS, AVERAGE_STEPS,
    AVERAGE_STEPS, AVERAGE_STEPS, AVERAGE_STEPS, AVERAGE_STEPS, AVERAGE_STEPS
  };
  memcpy(&s_data.metric_history[ActivityMetricStepCount], &step_history, sizeof(step_history));
}

void prv_set_sleep_history_avg() {
  const ActivityScalarStore AVERAGE_SLEEP = 5 * PBL_MIN_PER_HOUR;

  static const int32_t sleep_history[ACTIVITY_HISTORY_DAYS] = {
    AVERAGE_SLEEP, // This is 'today'
    AVERAGE_SLEEP, // Average sleep to make sure our median is fairly low
    AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP,
    AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP
  };
  memcpy(&s_data.metric_history[ActivityMetricSleepTotalSeconds], sleep_history,
         sizeof(sleep_history));
}

// ---------------------------------------------------------------------------------------
// Test that the activity reward triggers when it should, and doesn't trigger when it shouldn't
PBL_TEST(activity_insights, activity_reward_no_trigger_default_state) {
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());

  // Make sure we don't trigger in the default state (not above median, not active)
  s_data.steps_per_minute = 0;
  s_data.metric_history[ActivityMetricStepCount][0] = AVERAGE_STEPS;
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

PBL_TEST(activity_insights, activity_reward_no_trigger_below_avg) {
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());

  // Make sure that when we are active, we don't trigger without being above average
  s_data.steps_per_minute = 80;
  s_data.metric_history[ActivityMetricStepCount][0] = AVERAGE_STEPS;
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

PBL_TEST(activity_insights, activity_reward_no_trigger_not_active) {
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());

  // Make sure that being above average but not active doesn't trigger
  s_data.steps_per_minute = 0;
  s_data.metric_history[ActivityMetricStepCount][0] = HIGH_STEPS;
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

PBL_TEST(activity_insights, activity_reward_trigger) {
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());

  // This would trigger the insights if they weren't disabled
  s_data.steps_per_minute = 80;
  s_data.metric_history[ActivityMetricStepCount][0] = HIGH_STEPS;
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  //  // This tests multi day triggers if insights are enabled
  //  prv_minute_update(ACTIVE_MINUTES);
  //  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
  //  pbl_realtime_set(pbl_realtime() + 1 * SECONDS_PER_DAY);
  //  activity_insights_recalculate_stats();
  //  prv_minute_update(ACTIVE_MINUTES);
  //  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

PBL_TEST(activity_insights, disable_activity_reward) {
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());

  // Set up criteria to trigger reward
  s_data.steps_per_minute = 80;
  s_data.metric_history[ActivityMetricStepCount][0] = HIGH_STEPS;

  // Make sure setting enable to false actually disables things
  activity_insights_recalculate_stats();
  ActivityInsightSettings disabled_activity;
  activity_insights_settings_read(ACTIVITY_INSIGHTS_SETTINGS_ACTIVITY_REWARD, &disabled_activity);
  disabled_activity.enabled = false;
  prv_write_insight_settings(ACTIVITY_INSIGHTS_SETTINGS_ACTIVITY_REWARD, &disabled_activity);
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

// ---------------------------------------------------------------------------------------
// Make sure we don't push an activity pin when we have no history to compare against
PBL_TEST(activity_insights, activity_summary_no_history) {
  // Tests init with zero history

  // Set time to be after 8:30PM
  pbl_realtime_set((20 * PBL_SEC_PER_HOUR) + (40 * PBL_SEC_PER_MIN));

  activity_insights_init(pbl_realtime());

  // Provide non-zero step count
  s_data.metric_history[ActivityMetricStepCount][0] = 500;
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 0);
}

// ---------------------------------------------------------------------------------------
PBL_TEST(activity_insights, sleep_summary) {
  // Use reasonable insight settings
  prv_set_sleep_history_avg();

  // Let's start at 11:30pm
  struct pbl_tm start_tm = {
    // Thursday, Jan 1, 2015, 11:30pm
    .tm_hour = 23,
    .tm_min = 30,
    .tm_mday = 1,
    .tm_mon = 0,
    .tm_year = 115
  };
  prv_set_time(&start_tm);
  activity_insights_init(pbl_realtime());

  // Make sure we don't trigger while still asleep
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateLightSleep;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 0);

  // Put in a 1 hour sleep session that ends at 11pm. This is after
  // ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY (9pm), so it should be part of "tonight's" sleep.
  prv_add_sleep_session(22, 1); // Starting 22 hours from midnight of today

  // Awake until 11:45pm
  pbl_realtime_set(pbl_realtime() + 15 * PBL_SEC_PER_MIN);
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 15 * PBL_SEC_PER_MIN;

  // Should generate a pin
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);
  Uuid orig_id = s_last_timeline_id;

  // Advance to midnight and perform the midnight rollover logic
  pbl_realtime_set(pbl_realtime() + 15 * PBL_SEC_PER_MIN); // Puts us at midnight
  activity_insights_recalculate_stats();                   // Process the midnight rollover logic

  // Advance to 7:05am and add a sleep session from midnight to 7am
  pbl_realtime_set(pbl_realtime() + 7 * PBL_SEC_PER_HOUR + 5 * PBL_SEC_PER_MIN); // Puts us at 7:05
  prv_add_sleep_session(0, 7);

  // Make sure we update the existing pin as soon as we are awake. We shouldn't add another pin
  // because the sleep includes all sleep since ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY (9pm) the prior
  // day.
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 5 * PBL_SEC_PER_MIN;
  activity_insights_process_sleep_data(pbl_realtime());
  // Pin added should have been called again, but with the same UUID
  pbl_test_assert_eq(s_data.pins_added, 2);
  pbl_test_assert(uuid_equal(&orig_id, &s_last_timeline_id));

  // Make sure we don't trigger again for the same sleep session
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 60 * PBL_SEC_PER_MIN;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
}

// ---------------------------------------------------------------------------------------
// This makes sure the sleep summary properly handles the midnight rollover for non-UTC timezones
// since when there's no sleep, the enter/exit times will be set to midnight UTC and the metrics
// will return that time in localtime
PBL_TEST(activity_insights, sleep_summary_midnight_timezone) {
  // Set to a non-UTC timezone
  static TimezoneInfo tz = {
    .tm_gmtoff = -8 * PBL_SEC_PER_HOUR, // PST
  };
  time_util_update_timezone(&tz, 0, 0);
  pbl_realtime_set(time_util_get_midnight_of(pbl_realtime()) + tz.tm_gmtoff);

  prv_set_sleep_history_avg();

  activity_insights_init(pbl_realtime());

  // At midnight, enter/exit get set to midnight UTC (for PST, this is 4PM), total sleep is 0
  uint32_t midnight_local = ((24 + tz.tm_gmtoff) % 24) * PBL_SEC_PER_HOUR;

  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepExitAtSeconds][0] = midnight_local;
  s_data.metric_history[ActivityMetricSleepEnterAtSeconds][0] = midnight_local;
  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = 0;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 0);

  // Make sure pin is pushed once we have slept some
  prv_add_sleep_session(0, 7);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);
}

// ---------------------------------------------------------------------------------------
// Make sure that if you wake up for a short period of time, we'll move the sleep pin
PBL_TEST(activity_insights, sleep_summary_merge) {
  prv_set_sleep_history_avg();
  activity_insights_init(pbl_realtime());

  // Common metrics
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepEnterAtSeconds][0] = 0;

  // First session should always produce a pin
  prv_add_sleep_session(0, 7);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);
  Uuid orig_id = s_last_timeline_id;

  // Next session, < 1h after should move the pin
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  prv_add_sleep_session(0.5, 1.5);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
  pbl_test_assert(uuid_equal(&orig_id, &s_last_timeline_id));

  // Nap sessions shouldn't be added
  pbl_realtime_set(pbl_realtime() + 3 * PBL_SEC_PER_HOUR);
  prv_add_nap_session(2, 1);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
}

// ---------------------------------------------------------------------------------------
// Make sure that when the watch resets, we retain state properly
PBL_TEST(activity_insights, sleep_summary_power_cycle) {
  prv_set_sleep_history_avg();
  activity_insights_init(pbl_realtime());

  // Common metrics
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepEnterAtSeconds][0] = 0;

  // Push a pin
  pbl_realtime_set(pbl_realtime() + 5 * PBL_SEC_PER_HOUR);
  prv_add_sleep_session(0, 7);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);

  // Re-init (simulates power cycle) and make sure we don't add a pin again
  activity_insights_init(pbl_realtime());
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);

  // Make sure we still merge properly after a power cycle
  activity_insights_init(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  prv_add_sleep_session(0.5, 1.5);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
}

// ---------------------------------------------------------------------------------------
// Make sure we don't push a pin when we have no history to compare against
PBL_TEST(activity_insights, sleep_summary_no_history) {
  // Tests init with zero history

  activity_insights_init(pbl_realtime());

  // Make sure we don't trigger as soon as we're awake
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepExitAtSeconds][0] = 7 * PBL_SEC_PER_HOUR;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 0);
}

// ---------------------------------------------------------------------------------------
// The "activation delay" insights (the day 1 / day 4 / day 10 "pebble health nag"
// notifications) were removed from production in commit aaf2f45f3
// ("services/normal/activity_insights: remove pebble health nag"), which deleted the
// ActivationDelayInsight table and prv_do_activation_delay_insights() from
// activity_insights.c. activity_insights_process_minute_data() therefore no longer pushes any
// activation-delay notification. These cases now assert that contract: stepping the clock across
// the windows that used to trigger the day 1 / day 4 / day 10 nags produces no ANCS
// notifications.
PBL_TEST(activity_insights, activation_delay_insights_time_trigger) {
  time_t now = pbl_mktime(&s_init_time_tm);
  prv_set_activation_time(now);

  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  now += PBL_SEC_PER_DAY; // Jan 2 @ 10:00am
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  now += 8 * PBL_SEC_PER_HOUR; // Jan 2 @ 6:00pm - used to fire the day 1 nag
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  now += (3 * PBL_SEC_PER_DAY) + (2 * PBL_SEC_PER_HOUR); // Jan 5 @ 8:00pm
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  s_health_app_opened_version = 1;

  now += 30 * PBL_SEC_PER_MIN; // Jan 5 @ 8:30pm - used to fire the day 4 nag
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  now += 6 * PBL_SEC_PER_DAY; // Jan 11 @ 8:30pm - used to fire the day 10 nag
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

// ---------------------------------------------------------------------------------------
// See the note above: the activation-delay nag was removed in aaf2f45f3, so the 15-minute
// retry window that used to fire the day 1 nag now produces no notification either.
PBL_TEST(activity_insights, activation_delay_insights_fifteen_interval_trigger) {
  time_t now = pbl_mktime(&s_init_time_tm);
  prv_set_activation_time(now);

  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  now += PBL_SEC_PER_DAY + (8 * PBL_SEC_PER_HOUR) + (5 * PBL_SEC_PER_MIN); // Jan 2 @ 6:05pm
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  now += (10 * PBL_SEC_PER_MIN); // Jan 2 @ 6:15pm
  pbl_realtime_set(now);
  activity_insights_process_minute_data(now);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

// Make sure that when the watch resets, we retain state properly
PBL_TEST(activity_insights, nap_session_power_cycle) {
  // Enable this unit test when re-enabling nap session notifications
#if 0
  prv_set_sleep_history_avg();
  activity_insights_init(pbl_realtime());

  // Common metrics
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepEnterAtSeconds][0] = 0;

  // Push a pin
  pbl_realtime_set(pbl_realtime() + 5 * PBL_SEC_PER_HOUR);
  prv_add_nap_session(0, 1);
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);

  // Re-init (simulates power cycle) and make sure we don't add a pin again
  activity_insights_init(pbl_realtime());
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);

  // Make sure we still trigger properly after a power cycle
  activity_insights_init(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  prv_add_nap_session(0.5, 1.5);
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
#endif
}

// Make sure that when the watch resets, we retain state properly
PBL_TEST(activity_insights, walk_session_power_cycle) {
  activity_insights_init(pbl_realtime());
  // Common metrics
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  s_data.metric_history[ActivityMetricSleepEnterAtSeconds][0] = 0;

  // Push a pin
  pbl_realtime_set(pbl_realtime() + 5 * PBL_SEC_PER_HOUR);
  prv_add_walk_session(0, 1);
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 1);

  // Re-init (simulates power cycle) and make sure we don't add a pin again
  activity_insights_init(pbl_realtime());
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 1);

  // Make sure we still trigger properly after a power cycle
  activity_insights_init(pbl_realtime());
  prv_add_walk_session(0, 1);
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 2);
}

// ---------------------------------------------------------------------------------------
// A detected session reports the heart rate stored in its minute data
static void prv_push_detected_walk_session(uint8_t minute_heart_rate_bpm) {
  activity_insights_init(pbl_realtime());
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  s_data.minute_heart_rate_bpm = minute_heart_rate_bpm;

  pbl_realtime_set(pbl_realtime() + 5 * PBL_SEC_PER_HOUR);
  prv_add_walk_session(0, 1);
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  activity_insights_process_minute_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 1);
}

PBL_TEST(activity_insights, walk_session_notification_includes_hr) {
  prv_push_detected_walk_session(145);
  pbl_test_assert_eq(prv_get_notification_metric("Avg HR"), 145);
  // The minute without a reading is left out
  pbl_test_assert_eq(prv_get_notification_metric("Fat Burn"), 59);
  pbl_test_assert_eq(prv_get_notification_metric("Endurance"), -1);
  pbl_test_assert_eq(prv_get_notification_metric("Steps"), 3600);
}

PBL_TEST(activity_insights, walk_session_notification_omits_missing_hr) {
  prv_push_detected_walk_session(0);
  pbl_test_assert_eq(prv_get_notification_metric("Avg HR"), -1);
  pbl_test_assert_eq(prv_get_notification_metric("Fat Burn"), -1);
  pbl_test_assert_eq(prv_get_notification_metric("Steps"), 3600);
}

// ---------------------------------------------------------------------------------------
// Helpers for the sleep summary notification tests
static void prv_use_utc_timezone(void) {
  static TimezoneInfo tz = {
    .tm_gmtoff = 0,
  };
  time_util_update_timezone(&tz, 0, 0);
  prv_set_time(&s_init_time_tm);
}

// ---------------------------------------------------------------------------------------
// Within one sleep window (9pm-to-9pm local) the summary notification fires at most once,
// even when a later (false) sleep session extends the day's sleep bounds. The pin still
// updates silently.
PBL_TEST(activity_insights, sleep_summary_no_renotify_same_window) {
  prv_use_utc_timezone();
  prv_set_sleep_history_avg();

  // Init at Thursday 10:00am, then advance to 11:30pm - past the 9pm cutoff, so Thursday
  // night's sleep window has started
  activity_insights_init(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 13 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  // Sleep 10pm-11pm, awake at 11:30pm: pushes tonight's pin, no notification yet
  prv_add_sleep_session(22, 1);
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);
  Uuid orig_id = s_last_timeline_id;
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // Advance past midnight, sleep midnight-7am, awake at 7:05am Friday - same sleep window
  pbl_realtime_set(pbl_realtime() + 30 * PBL_SEC_PER_MIN);
  activity_insights_recalculate_stats();
  pbl_realtime_set(pbl_realtime() + 7 * PBL_SEC_PER_HOUR + 5 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(1, 7);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
  pbl_test_assert(uuid_equal(&orig_id, &s_last_timeline_id));

  // Be active for a couple of minutes, then pass the 30 minute post-wake mark: the summary
  // notification fires exactly once
  s_data.steps_per_minute = 80;
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 28 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  // Same window, hours later: a false sleep session 4:30pm-5:30pm extends the bounds. The
  // pin updates in place but no second notification may fire.
  pbl_realtime_set(pbl_realtime() + 10 * PBL_SEC_PER_HOUR + 25 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(9.5, 1);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 3);
  pbl_test_assert(uuid_equal(&orig_id, &s_last_timeline_id));

  // Stay active past the 30 minute post-exit mark - still only one notification
  prv_minute_update(2);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

// ---------------------------------------------------------------------------------------
// A time zone change (travel or DST) shifts the local 9pm cutoff, but it is still the same
// sleep window: the summary notification must not fire again
PBL_TEST(activity_insights, sleep_summary_no_renotify_timezone_change) {
  prv_use_utc_timezone();
  prv_set_sleep_history_avg();

  activity_insights_init(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 13 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;

  // Sleep 10pm-11pm Thursday and midnight-7am Friday, notification at 7:35am
  prv_add_sleep_session(22, 1);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 30 * PBL_SEC_PER_MIN);
  activity_insights_recalculate_stats();
  pbl_realtime_set(pbl_realtime() + 7 * PBL_SEC_PER_HOUR + 5 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(1, 7);
  activity_insights_process_sleep_data(pbl_realtime());
  s_data.steps_per_minute = 80;
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 28 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  // Travel one time zone west, later that morning
  static TimezoneInfo tz = {
    .tm_gmtoff = -1 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz, 0, 0);
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  activity_insights_process_sleep_data(pbl_realtime());
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 30 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  // And back east again
  tz.tm_gmtoff = 0;
  time_util_update_timezone(&tz, 0, 0);
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR);
  activity_insights_process_sleep_data(pbl_realtime());
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 30 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

// ---------------------------------------------------------------------------------------
// A new sleep window (past the 9pm cutoff) resets the notification guard: the next night's
// sleep notifies again
PBL_TEST(activity_insights, sleep_summary_notify_next_window) {
  prv_use_utc_timezone();
  prv_set_sleep_history_avg();

  activity_insights_init(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 13 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;

  // Night 1: sleep 10pm-11pm Thursday and midnight-7am Friday, notification at 7:35am
  prv_add_sleep_session(22, 1);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 30 * PBL_SEC_PER_MIN);
  activity_insights_recalculate_stats();
  pbl_realtime_set(pbl_realtime() + 7 * PBL_SEC_PER_HOUR + 5 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(1, 7);
  activity_insights_process_sleep_data(pbl_realtime());
  s_data.steps_per_minute = 80;
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 28 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  Uuid night1_id = s_last_timeline_id;

  // Night 2: 11pm-11:30pm Friday is past the 9pm cutoff, starting a new sleep window with
  // a new pin
  pbl_realtime_set(pbl_realtime() + 16 * PBL_SEC_PER_HOUR + 15 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(16, 0.5);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert(!uuid_equal(&night1_id, &s_last_timeline_id));

  // Sleep midnight-6:30am Saturday; the notification fires again for the new window
  pbl_realtime_set(pbl_realtime() + 6 * PBL_SEC_PER_HOUR + 45 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(0.5, 6.5);
  activity_insights_process_sleep_data(pbl_realtime());
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 28 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);
}

// ---------------------------------------------------------------------------------------
// A sleep exit in the middle of the night is not a plausible wake-up, so it must not notify.
// Skipping must not consume the window's notification: the real morning wake-up still does.
PBL_TEST(activity_insights, sleep_summary_notification_wake_window_gate) {
  prv_use_utc_timezone();
  prv_set_sleep_history_avg();

  activity_insights_init(pbl_realtime());
  pbl_realtime_set(pbl_realtime() + 13 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);

  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 30 * PBL_SEC_PER_MIN;

  // Sleep 10pm-11pm Thursday, awake at 11:30pm
  prv_add_sleep_session(22, 1);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 1);

  // Sleep midnight-2am, awake at 2:05am with some activity: exit is outside the wake
  // window, so no notification
  pbl_realtime_set(pbl_realtime() + 2 * PBL_SEC_PER_HOUR + 35 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(1, 2);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 2);
  s_data.steps_per_minute = 80;
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 28 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // Back to sleep 3am-7am; the real morning wake-up still notifies
  pbl_realtime_set(pbl_realtime() + 4 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN);
  prv_add_sleep_session(1, 4);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.pins_added, 3);
  prv_minute_update(2);
  pbl_realtime_set(pbl_realtime() + 28 * PBL_SEC_PER_MIN);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

// ---------------------------------------------------------------------------------------
// End-of-workout session notification metrics
static void prv_push_session_notification(ActivitySessionType type, int32_t active_kcalories) {
  ActivitySession session = {
    .type = type,
    .start_utc = pbl_realtime(),
    .length_min = 30,
    .step_data = {
      .steps = 3000,
      .active_kcalories = active_kcalories,
      .resting_kcalories = 100,
      .distance_meters = 2000,
    },
  };
  activity_insights_push_activity_session_notification(pbl_realtime(), &session, 120, nullptr);
}

// A manual "Workout" (Open) session should report its active calories, just like Run and Walk.
PBL_TEST(activity_insights, open_session_notification_includes_calories) {
  prv_push_session_notification(ActivitySessionType_Open, 250);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(prv_get_notification_metric("Active Calories"), 250);
}

// Open workouts are often stationary, where the distance-based estimate is 0. Skip the row
// rather than showing a misleading zero.
PBL_TEST(activity_insights, open_session_notification_omits_zero_calories) {
  prv_push_session_notification(ActivitySessionType_Open, 0);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(prv_get_notification_metric("Active Calories"), -1);
}

PBL_TEST(activity_insights, every_workout_type_notifies) {
  int shown = 0;
  for (int type = ActivitySessionType_Walk; type < ActivitySessionTypeCount; type++) {
    prv_push_session_notification(type, 250);
    pbl_test_assert_eq(s_data.notifs_shown, ++shown);
    pbl_test_assert_eq(prv_get_notification_metric("Active Calories"), 250);
  }
}

// Regression guard: Run always reports the row, even when the value is zero.
PBL_TEST(activity_insights, run_session_notification_includes_zero_calories) {
  prv_push_session_notification(ActivitySessionType_Run, 0);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(prv_get_notification_metric("Active Calories"), 0);
}

// ---------------------------------------------------------------------------------------
// Test that the sleep summary follows the 7 to 9 hour recommendation before the user's typical
#define HOURS(h) ((int32_t)((h) * PBL_SEC_PER_HOUR))

static void prv_assert_sleep_fmt(int32_t total, int32_t average, const char *needle, bool expect) {
  for (ActivityInsightsStyle style = 0; style < ActivityInsightsStyleCount; style++) {
    for (int variant = 0; variant < 2; variant++) {
      const char *fmt = prv_get_sleep_summary_fmt(total, average, variant, style);
      pbl_test_assert(fmt);
      pbl_test_assert_msg((strstr(fmt, needle) != nullptr) == expect, "%s", fmt);
    }
  }
}

PBL_TEST(activity_insights, sleep_summary_duration_bands) {
  activity_insights_init(pbl_realtime());

  // Long nights are above the typical, but must not be praised as such
  prv_assert_sleep_fmt(HOURS(11), HOURS(8), "typical", false);
  prv_assert_sleep_fmt(HOURS(9.5), HOURS(7), "typical", false);

  // A short night is never "on average", even for someone who usually sleeps little
  prv_assert_sleep_fmt(HOURS(5), HOURS(5), "typical", false);
  prv_assert_sleep_fmt(HOURS(5), HOURS(5), "Keep it up", false);
  prv_assert_sleep_fmt(HOURS(5), HOURS(8), "typical", false);

  // 6 to 7 hours: a nudge unless it's already below the typical
  prv_assert_sleep_fmt(HOURS(6.5), HOURS(6), "typical", false);
  prv_assert_sleep_fmt(HOURS(6.5), HOURS(8), "below your typical", true);

  // Within 7 to 9 hours the comparison with the typical still applies
  prv_assert_sleep_fmt(HOURS(8.5), HOURS(7), "above your typical", true);

  // Variants past the end are rejected
  pbl_test_assert_ptr_eq(
      prv_get_sleep_summary_fmt(HOURS(11), HOURS(8), 2, ActivityInsightsStyle_Standard), nullptr);
  pbl_test_assert_ptr_eq(
      prv_get_sleep_summary_fmt(HOURS(11), HOURS(8), 2, ActivityInsightsStyle_Playful), nullptr);
}

static int prv_count_int_conversions(const char *fmt) {
  int count = 0;
  for (const char *p = strstr(fmt, "%d"); p; p = strstr(p + 2, "%d")) {
    count++;
  }
  return count;
}

PBL_TEST(activity_insights, sleep_summary_playful) {
  activity_insights_init(pbl_realtime());

  // Playful copy replaces the copy of each band outside the recommended range, and takes the
  // same arguments
  const int32_t nights[][2] = {
    {HOURS(5), HOURS(8)},
    {HOURS(6.5), HOURS(6)},
    {HOURS(9.5), HOURS(7)},
    {HOURS(11), HOURS(8)},
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(nights); i++) {
    for (int variant = 0; variant < 2; variant++) {
      const char *plain = prv_get_sleep_summary_fmt(nights[i][0], nights[i][1], variant,
                                                    ActivityInsightsStyle_Standard);
      const char *playful = prv_get_sleep_summary_fmt(nights[i][0], nights[i][1], variant,
                                                      ActivityInsightsStyle_Playful);
      pbl_test_assert(plain && playful);
      pbl_test_assert(strcmp(plain, playful) != 0);
      pbl_test_assert_eq(prv_count_int_conversions(playful), prv_count_int_conversions(plain));
    }
  }

  // Within the recommended range the copy is the same
  pbl_test_assert_ptr_eq(
      prv_get_sleep_summary_fmt(HOURS(8), HOURS(8), 0, ActivityInsightsStyle_Playful),
      prv_get_sleep_summary_fmt(HOURS(8), HOURS(8), 0, ActivityInsightsStyle_Standard));
}

PBL_TEST(activity_insights, sleep_pin_duration_bands) {
  activity_insights_init(pbl_realtime());

  for (ActivityInsightsStyle style = 0; style < ActivityInsightsStyleCount; style++) {
    pbl_test_assert(prv_get_sleep_pin_body(HOURS(11), HOURS(8), style));
    pbl_test_assert(prv_get_sleep_pin_body(HOURS(9.5), HOURS(9.5), style));
    pbl_test_assert(prv_get_sleep_pin_body(HOURS(5), HOURS(5), style));
    pbl_test_assert(prv_get_sleep_pin_body(HOURS(6.5), HOURS(6), style));
    pbl_test_assert_ptr_eq(prv_get_sleep_pin_body(HOURS(6.5), HOURS(8), style), nullptr);
    pbl_test_assert_ptr_eq(prv_get_sleep_pin_body(HOURS(8), HOURS(7), style), nullptr);
  }
  pbl_test_assert(
      strcmp(prv_get_sleep_pin_body(HOURS(5), HOURS(5), ActivityInsightsStyle_Standard),
             prv_get_sleep_pin_body(HOURS(5), HOURS(5), ActivityInsightsStyle_Playful)) != 0);
}

// ---------------------------------------------------------------------------------------
// Activity summary trigger time tests
static time_t prv_init_activity_summary_test(void) {
  prv_use_utc_timezone();
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());
  s_data.metric_history[ActivityMetricStepCount][0] = AVERAGE_STEPS;
  return time_util_get_midnight_of(pbl_realtime());
}

static void prv_process_minute_at(time_t utc_sec) {
  pbl_realtime_set(utc_sec);
  activity_insights_process_minute_data(utc_sec);
}

PBL_TEST(activity_insights, activity_summary_default_time) {
  const time_t midnight = prv_init_activity_summary_test();
  const time_t trigger_utc = midnight + (20 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN);

  prv_process_minute_at(trigger_utc - PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 0);
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  prv_process_minute_at(trigger_utc);
  pbl_test_assert_eq(s_data.pins_added, 1);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(s_data.last_pin_timestamp, trigger_utc);
  pbl_test_assert_eq(s_data.last_notif_timestamp, trigger_utc);
  const Uuid pin_id = s_last_timeline_id;

  prv_process_minute_at(midnight + (21 * PBL_SEC_PER_HOUR));
  pbl_test_assert_eq(s_data.pins_added, 2);
  pbl_test_assert(uuid_equal(&pin_id, &s_last_timeline_id));
  pbl_test_assert_eq(s_data.notifs_shown, 1);
}

PBL_TEST(activity_insights, activity_summary_custom_time) {
  s_activity_summary_minute = (22 * PBL_MIN_PER_HOUR) + 30;
  const time_t midnight = prv_init_activity_summary_test();
  const time_t trigger_utc = midnight + (s_activity_summary_minute * PBL_SEC_PER_MIN);

  prv_process_minute_at(midnight + (20 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN));
  pbl_test_assert_eq(s_data.pins_added, 0);
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  prv_process_minute_at(trigger_utc - PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 0);
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  prv_process_minute_at(trigger_utc);
  pbl_test_assert_eq(s_data.pins_added, 1);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(s_data.last_pin_timestamp, trigger_utc);
  pbl_test_assert_eq(s_data.last_notif_timestamp, trigger_utc);
  const Uuid pin_id = s_last_timeline_id;

  prv_process_minute_at(midnight + (23 * PBL_SEC_PER_HOUR));
  pbl_test_assert_eq(s_data.pins_added, 2);
  pbl_test_assert(uuid_equal(&pin_id, &s_last_timeline_id));
  pbl_test_assert_eq(s_data.notifs_shown, 1);
}

PBL_TEST(activity_insights, activity_summary_after_configured_time_no_notif) {
  s_activity_summary_minute = 21 * PBL_MIN_PER_HOUR;
  const time_t midnight = prv_init_activity_summary_test();
  const time_t expected_pin_utc = midnight + (s_activity_summary_minute * PBL_SEC_PER_MIN);

  prv_process_minute_at(expected_pin_utc + (5 * PBL_SEC_PER_MIN));
  pbl_test_assert_eq(s_data.pins_added, 1);
  pbl_test_assert_eq(s_data.last_pin_timestamp, expected_pin_utc);
  pbl_test_assert_eq(s_data.notifs_shown, 0);
}

PBL_TEST(activity_insights, activity_summary_late_night_boundary) {
  s_activity_summary_minute = PBL_MIN_PER_DAY - 1;
  const time_t midnight = prv_init_activity_summary_test();
  const time_t trigger_utc = midnight + (s_activity_summary_minute * PBL_SEC_PER_MIN);

  prv_process_minute_at(trigger_utc - PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 0);
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  prv_process_minute_at(trigger_utc);
  pbl_test_assert_eq(s_data.pins_added, 1);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(s_data.last_pin_timestamp, trigger_utc);
  pbl_test_assert_eq(s_data.last_notif_timestamp, trigger_utc);
}

// ---------------------------------------------------------------------------------------
// Rewards are off by default; the phone can turn them on through the settings file
static void prv_enable_insight(const char *name) {
  ActivityInsightSettings settings;
  activity_insights_settings_read(name, &settings);
  settings.enabled = true;
  prv_write_insight_settings(name, &settings);
  activity_insights_recalculate_stats();
}

PBL_TEST(activity_insights, sleep_reward_enabled) {
  const ActivityScalarStore AVERAGE_SLEEP = 5 * PBL_MIN_PER_HOUR;
  const ActivityScalarStore GOOD_SLEEP = 8 * PBL_MIN_PER_HOUR;
  static const int32_t sleep_history[ACTIVITY_HISTORY_DAYS] = {
    GOOD_SLEEP,    GOOD_SLEEP,    GOOD_SLEEP,    GOOD_SLEEP,    AVERAGE_SLEEP,
    AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP, AVERAGE_SLEEP,
  };
  memcpy(&s_data.metric_history[ActivityMetricSleepTotalSeconds], sleep_history,
         sizeof(sleep_history));
  activity_insights_init(pbl_realtime());
  prv_enable_insight(ACTIVITY_INSIGHTS_SETTINGS_SLEEP_REWARD);

  // still asleep
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateLightSleep;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  // not awake long enough
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = PBL_SEC_PER_HOUR;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  // not over the target
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 2 * PBL_SEC_PER_HOUR;
  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = AVERAGE_SLEEP;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 0);

  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = GOOD_SLEEP;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_test_assert_eq(s_data.last_notif_timestamp, pbl_realtime());

  // at most once a week, also across a reboot
  pbl_realtime_set(pbl_realtime() + PBL_SEC_PER_DAY);
  activity_insights_process_sleep_data(pbl_realtime());
  activity_insights_init(pbl_realtime());
  prv_enable_insight(ACTIVITY_INSIGHTS_SETTINGS_SLEEP_REWARD);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 1);

  pbl_realtime_set(pbl_realtime() + 7 * PBL_SEC_PER_DAY);
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 2);
}

PBL_TEST(activity_insights, sleep_reward_needs_good_history) {
  const ActivityScalarStore AVERAGE_SLEEP = 5 * PBL_MIN_PER_HOUR;
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    s_data.metric_history[ActivityMetricSleepTotalSeconds][i] = AVERAGE_SLEEP;
  }
  activity_insights_init(pbl_realtime());
  prv_enable_insight(ACTIVITY_INSIGHTS_SETTINGS_SLEEP_REWARD);

  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricSleepStateSeconds][0] = 3 * PBL_SEC_PER_HOUR;
  s_data.metric_history[ActivityMetricSleepTotalSeconds][0] = 9 * PBL_MIN_PER_HOUR;
  activity_insights_process_sleep_data(pbl_realtime());
  pbl_test_assert_eq(s_data.notifs_shown, 0);
}

PBL_TEST(activity_insights, activity_reward_enabled) {
  prv_set_step_history_avg();
  activity_insights_init(pbl_realtime());
  prv_enable_insight(ACTIVITY_INSIGHTS_SETTINGS_ACTIVITY_REWARD);
  s_data.metric_history[ActivityMetricSleepState][0] = ActivitySleepStateAwake;
  s_data.metric_history[ActivityMetricStepCount][0] = HIGH_STEPS;

  // active, but not for long enough yet
  s_data.steps_per_minute = 80;
  prv_minute_update(ACTIVE_MINUTES - 1);
  pbl_test_assert_eq(s_data.notifs_shown, 0);
  prv_minute_update(1);
  pbl_test_assert_eq(s_data.notifs_shown, 1);

  // once a day
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
  pbl_realtime_set(pbl_realtime() + PBL_SEC_PER_DAY);
  prv_minute_update(ACTIVE_MINUTES);
  pbl_test_assert_eq(s_data.notifs_shown, 2);

  // a break resets the active minutes
  pbl_realtime_set(pbl_realtime() + PBL_SEC_PER_DAY);
  s_data.steps_per_minute = 0;
  prv_minute_update(1);
  s_data.steps_per_minute = 80;
  prv_minute_update(1);
  pbl_test_assert_eq(s_data.notifs_shown, 2);
  prv_minute_update(1);
  pbl_test_assert_eq(s_data.notifs_shown, 3);
}

// ---------------------------------------------------------------------------------------
// A deleted activity summary pin is not added again that day
PBL_TEST(activity_insights, activity_summary_pin_deleted) {
  const time_t midnight = prv_init_activity_summary_test();
  const time_t trigger_utc = midnight + (20 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN);
  pbl_test_assert(s_blobdb_subscription);

  prv_process_minute_at(trigger_utc);
  pbl_test_assert_eq(s_data.pins_added, 1);
  Uuid pin_id = s_last_timeline_id;

  // another database, or another pin, is ignored
  prv_blobdb_change(BlobDBIdReminders, BlobDBEventTypeDelete, &pin_id);
  const Uuid other = UUID_INVALID;
  prv_blobdb_change(BlobDBIdPins, BlobDBEventTypeDelete, &other);
  prv_process_minute_at(trigger_utc + 31 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 2);

  prv_blobdb_change(BlobDBIdPins, BlobDBEventTypeDelete, &pin_id);
  prv_process_minute_at(trigger_utc + 62 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 2);
}

// Lost changes: the pin is looked up again
PBL_TEST(activity_insights, activity_summary_pin_deleted_while_changes_lost) {
  const time_t midnight = prv_init_activity_summary_test();
  const time_t trigger_utc = midnight + (20 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN);
  prv_process_minute_at(trigger_utc);
  pbl_test_assert_eq(s_data.pins_added, 1);

  s_blobdb_change = (struct blob_db_change){.lost = true};
  s_blobdb_subscription->fn(&s_blobdb_change, s_blobdb_subscription->context);
  prv_process_minute_at(trigger_utc + 31 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 2);

  s_timeline_exists = false;
  s_blobdb_subscription->fn(&s_blobdb_change, s_blobdb_subscription->context);
  prv_process_minute_at(trigger_utc + 62 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 2);
}

// A reboot after the user deleted today's activity summary pin keeps it deleted
PBL_TEST(activity_insights, activity_summary_pin_deleted_before_reboot) {
  const time_t midnight = prv_init_activity_summary_test();
  const time_t trigger_utc = midnight + (20 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN);
  prv_process_minute_at(trigger_utc);
  pbl_test_assert_eq(s_data.pins_added, 1);

  s_timeline_exists = false;
  activity_insights_init(pbl_realtime());
  prv_process_minute_at(trigger_utc + 31 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(s_data.pins_added, 1);
}

// ---------------------------------------------------------------------------------------
// QA helpers push every kind of pin and notification
PBL_TEST(activity_insights, test_push_helpers) {
  activity_insights_init(pbl_realtime());

  activity_insights_test_push_summary_pins();
  fake_sys_work_callbacks_invoke_pending();
  // 4 activity and 4 sleep pins, 5 activity and 4 sleep notifications per variant
  pbl_test_assert_eq(s_data.pins_added, 8);
  pbl_test_assert(s_data.notifs_shown >= 9);

  s_data.notifs_shown = 0;
  activity_insights_test_push_rewards();
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_data.notifs_shown, 2);

  s_data.notifs_shown = 0;
  activity_insights_test_push_walk_run_sessions();
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_data.notifs_shown, 3);

  s_data.pins_added = 0;
  s_data.notifs_shown = 0;
  activity_insights_test_push_nap_session();
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_data.pins_added, 1);
  pbl_test_assert_eq(s_data.notifs_shown, 1);
}

// ---------------------------------------------------------------------------------------
// Insight state on flash

void prv_restore_sleep_pin_state(struct pbl_settings_file *file, time_t now_utc,
                                 SleepPinState *state);
int prv_save_sleep_pin_state(const SleepPinState *state);
void prv_restore_summary_pin_state(struct pbl_settings_file *file, time_t now_utc,
                                   SummaryPinLastState *state);
int prv_save_summary_pin_state(const SummaryPinLastState *state);

PBL_TEST(activity_insights, restore_32_bit_state) {
  struct pbl_settings_file *file = activity_private_settings_open();
  const Uuid uuid = UuidMake(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
  // Past 2106, so the stored times wrap
  const time_t now = 5000000000LL;

  const SleepPinStateStored sleep_stored = {
    .last_triggered_utc = (uint32_t)(now - 1000),
    .uuid = uuid,
    .first_enter_utc = (uint32_t)(now - 10000),
    .active_minutes = 42,
    .notified = true,
    .window_utc = (uint32_t)(now - 20000),
  };
  ActivitySettingsKey key = ActivitySettingsKeyInsightSleepSummaryState;
  pbl_test_assert_ok(
      pbl_settings_set(file, &key, sizeof(key), &sleep_stored, sizeof(sleep_stored)));
  SleepPinState sleep = {};
  prv_restore_sleep_pin_state(file, now, &sleep);
  pbl_test_assert(sleep.last_triggered_utc == now - 1000);
  pbl_test_assert(sleep.first_enter_utc == now - 10000);
  pbl_test_assert(sleep.window_utc == now - 20000);
  pbl_test_assert(uuid_equal(&sleep.uuid, &uuid));
  pbl_test_assert_eq(sleep.active_minutes, 42);
  pbl_test_assert(sleep.notified && !sleep.removed);

  // Older states, without window_utc, don't restore
  pbl_test_assert_ok(pbl_settings_set(file, &key, sizeof(key), &sleep_stored,
                                      offsetof(SleepPinStateStored, window_utc)));
  sleep = (SleepPinState){};
  prv_restore_sleep_pin_state(file, now, &sleep);
  pbl_test_assert(sleep.last_triggered_utc == 0);

  const SummaryPinLastStateStored summary_stored = {
    .last_triggered_utc = (uint32_t)(now - 1000),
    .uuid = uuid,
  };
  key = ActivitySettingsKeyInsightActivitySummaryState;
  pbl_test_assert_ok(
      pbl_settings_set(file, &key, sizeof(key), &summary_stored, sizeof(summary_stored)));
  SummaryPinLastState summary = {};
  prv_restore_summary_pin_state(file, now, &summary);
  pbl_test_assert(summary.last_triggered_utc == now - 1000);
  pbl_test_assert(uuid_equal(&summary.uuid, &uuid));
  activity_private_settings_close(file);
}

PBL_TEST(activity_insights, save_32_bit_state) {
  const Uuid uuid = UuidMake(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
  const time_t now = 5000000000LL;

  // Saved in the layout earlier firmware reads, and read back
  const SleepPinState sleep = {
    .last_triggered_utc = now - 1000,
    .uuid = uuid,
    .first_enter_utc = now - 10000,
    .active_minutes = 42,
    .removed = true,
    .window_utc = now - 20000,
  };
  pbl_test_assert_eq(prv_save_sleep_pin_state(&sleep), 0);
  const SummaryPinLastState summary = {.last_triggered_utc = now - 1000, .uuid = uuid};
  pbl_test_assert_eq(prv_save_summary_pin_state(&summary), 0);

  struct pbl_settings_file *file = activity_private_settings_open();
  ActivitySettingsKey key = ActivitySettingsKeyInsightSleepSummaryState;
  pbl_test_assert_eq(pbl_settings_get_len(file, &key, sizeof(key)), 36);
  SleepPinStateStored sleep_stored;
  pbl_test_assert_ok(
      pbl_settings_get(file, &key, sizeof(key), &sleep_stored, sizeof(sleep_stored)));
  pbl_test_assert_eq(sleep_stored.last_triggered_utc, (uint32_t)(now - 1000));
  pbl_test_assert_eq(sleep_stored.window_utc, (uint32_t)(now - 20000));
  pbl_test_assert_eq(sleep_stored.removed, 1);
  SleepPinState sleep_restored = {};
  prv_restore_sleep_pin_state(file, now, &sleep_restored);
  pbl_test_assert(sleep_restored.last_triggered_utc == sleep.last_triggered_utc);
  pbl_test_assert(sleep_restored.first_enter_utc == sleep.first_enter_utc);
  pbl_test_assert(sleep_restored.window_utc == sleep.window_utc);
  pbl_test_assert(uuid_equal(&sleep_restored.uuid, &uuid));
  pbl_test_assert_eq(sleep_restored.active_minutes, 42);
  pbl_test_assert(sleep_restored.removed && !sleep_restored.notified);

  key = ActivitySettingsKeyInsightActivitySummaryState;
  pbl_test_assert_eq(pbl_settings_get_len(file, &key, sizeof(key)), 20);
  SummaryPinLastState summary_restored = {};
  prv_restore_summary_pin_state(file, now, &summary_restored);
  pbl_test_assert(summary_restored.last_triggered_utc == now - 1000);
  pbl_test_assert(uuid_equal(&summary_restored.uuid, &uuid));
  activity_private_settings_close(file);
}

PBL_TEST(activity_insights, times_stored_as_32_bits) {
  // Past 2106, so the stored times wrap
  const time_t now = 5000000000LL;
  pbl_realtime_set(now);
  struct pbl_settings_file *file = activity_private_settings_open();
  const ActivitySettingsKey keys[] = {
    ActivitySettingsKeyInsightSleepRewardTime,
    ActivitySettingsKeyInsightActivityRewardTime,
    ActivitySettingsKeyInsightNapSessionTime,
    ActivitySettingsKeyInsightActivitySessionTime,
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(keys); i++) {
    pbl_test_assert_ok(activity_private_settings_set_time(file, keys[i], now - 1000 - (time_t)i));
    pbl_test_assert_eq(pbl_settings_get_len(file, &keys[i], sizeof(keys[i])), sizeof(uint32_t));
    pbl_test_assert(activity_private_settings_get_time(file, keys[i], now) ==
                    now - 1000 - (time_t)i);
  }
  // Unset stays unset
  const ActivitySettingsKey unset = ActivitySettingsKeyLastStepActivityUTC;
  pbl_test_assert(activity_private_settings_get_time(file, unset, now) == 0);
  activity_private_settings_close(file);
}
