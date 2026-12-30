/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/types.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <pbl_test.h>
#include <pebble/applib/accel_service.h>
#include <pebble/applib/data_logging.h>
#include <pebble/applib/health_service.h>
#include <pebble/applib/health_service_private.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_algorithm.h>
#include <pebble/services/activity/activity_private.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/services/activity/kraepelin/activity_algorithm_kraepelin.h>
#include <pebble/services/data_logging/data_logging_service.h>
#include <pebble/services/hrm/hrm_manager_private.h>
#include <pebble/services/protobuf_log/protobuf_log.h>
#include <pebble/services/time.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/shell/prefs.h>
#include <pebble/syscalls.h>
#include <sys/stat.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

// Stubs
#include <pbl/util/testing.h>

#include <stubs_dark_mode_updater.h>

void prefs_sync_init(void) {
}

// Fakes
#include <fake_accel_service.h>
#include <fake_cron.h>
#include <fake_pbl_std.h>
#include <fake_pebble_tasks.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>

// We start time out at 5pm on Jan 1, 2015 for all of these tests
static const struct pbl_tm s_init_time_tm = {
  // Thursday, Jan 1, 2015, 5:pm
  .tm_hour = 17,
  .tm_mday = 1,
  .tm_mon = 0,
  .tm_year = 115
};

#define ACTIVITY_FIXTURE_PATH "activity"

// The expected resting kcalories is determined empirically from a known good commit and
// is based on the current time of day and the user's weight, age etc.
const int s_exp_5pm_resting_kcalories = 1031;
const int s_exp_full_day_resting_kcalories = 1455;

// Stub for health tracking disabled UI
void health_tracking_ui_feature_show_disabled(void) {
}

// These are declared as PBL_T_STATIC in activity.c
void prv_hrm_subscription_cb(PebbleHRMEvent *hrm_event, void *context);
void prv_spo2_subscription_cb(PebbleHRMEvent *hrm_event, void *context);
void prv_minute_sys_work_cb(void *data);

void hrm_manager_handle_prefs_changed(void) {
}

#define ASSERT_EQUAL_I(i1, i2, file, line)                                              \
  do {                                                                                  \
    if ((i1) != (i2)) {                                                                 \
      pbl_test_fail_at(file, line, "%s != %s: %lld != %lld", #i1, #i2, (long long)(i1), \
                       (long long)(i2));                                                \
    }                                                                                   \
  } while (0)

// ======================================================================================
// Misc stubs
static HealthServiceState s_health_service;

HealthServiceState *app_state_get_health_service_state(void) {
  return &s_health_service;
}

HealthServiceState *worker_state_get_health_service_state(void) {
  pbl_test_fail("should never be called");
  return nullptr;
}

// Health events the activity service published
typedef void (*HealthEventCallback)(const struct health_event *event);
static uint32_t s_num_health_events;
static struct health_event s_last_health_event;
static HealthEventCallback s_health_event_cb;

void health_events_notify(const struct health_event *event) {
  s_num_health_events++;
  s_last_health_event = *event;
  if (s_health_event_cb) {
    s_health_event_cb(event);
  }
}

static void prv_reset_health_events(HealthEventCallback cb) {
  s_num_health_events = 0;
  s_health_event_cb = cb;
}

static UnitsDistance s_units_distance_result;

UnitsDistance sys_shell_prefs_get_units_distance(void) {
  return s_units_distance_result;
}

int32_t vibes_get_vibe_strength(void) {
  return VIBE_STRENGTH_OFF;
}

HRMSessionRef s_hrm_next_session_ref = 1;
static uint32_t s_hrm_manager_update_interval;
static int s_hrm_manager_num_update_interval_changes;
static uint16_t s_hrm_manager_expire_s;
HRMSessionRef hrm_manager_subscribe_with_callback(AppInstallId app_id, uint32_t update_interval_s,
                                                  uint16_t expire_s, HRMFeature features,
                                                  bool low_latency, HRMSubscriberCallback callback,
                                                  void *context) {
  s_hrm_manager_update_interval = update_interval_s;
  s_hrm_manager_expire_s = expire_s;
  return s_hrm_next_session_ref++;
}

bool sys_hrm_manager_unsubscribe(HRMSessionRef session) {
  pbl_test_assert(session < s_hrm_next_session_ref);
  return true;
}

static HRMFeature s_hrm_manager_last_features;
bool sys_hrm_manager_set_features(HRMSessionRef session, HRMFeature features) {
  s_hrm_manager_last_features = features;
  return true;
}

bool hrm_manager_has_continuous_green_subscriber(void) {
  return false;
}

bool sys_hrm_manager_set_update_interval(HRMSessionRef session, uint32_t update_interval_s,
                                         uint16_t expire_s) {
  pbl_test_assert(session < s_hrm_next_session_ref);
  s_hrm_manager_update_interval = update_interval_s;
  s_hrm_manager_expire_s = expire_s;
  s_hrm_manager_num_update_interval_changes++;
  return true;
}

HRMSessionRef sys_hrm_manager_app_subscribe(AppInstallId app_id, uint32_t update_interval_s,
                                            uint16_t expire_s, HRMFeature features) {
  return HRM_INVALID_SESSION_REF;
}

HRMSessionRef sys_hrm_manager_get_app_subscription(AppInstallId app_id) {
  return HRM_INVALID_SESSION_REF;
}

bool sys_hrm_manager_get_subscription_info(HRMSessionRef session, AppInstallId *app_id,
                                           uint32_t *update_interval_s, uint16_t *expire_s,
                                           HRMFeature *features) {
  return false;
}

AppInstallId app_get_app_id(void) {
  return 1;
}

// ======================================================================================
// Queue stubs, to support the semaphore that activity.c uses to block on a kernel BG callback
int s_queue_value = 0;
static bool s_sys_work_stalled;

void pbl_sem_init(struct pbl_sem *s, uint32_t initial, uint32_t limit) {
}

int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  if (s_sys_work_stalled) {
    fake_rtc_increment_ticks(PBL_TICK_HZ);
    return -EAGAIN;
  }
  while (s_queue_value <= 0) {
    fake_sys_work_callbacks_invoke_pending();
  }
  s_queue_value--;
  return 0;
}

void pbl_sem_give(struct pbl_sem *s) {
  s_queue_value++;
}

// =============================================================================================
// Data logging stubs
typedef enum {
  DataLoggingSession_AccelSamples = 1,
  DataLoggingSession_ActivitySessions = 2,
} DataLoggingSession_ID;

// Logged items
static bool s_dls_accel_samples_created;
static int s_num_dls_accel_records;
static ActivityRawSamplesRecord s_dls_accel_records[100];

static bool s_dls_activity_sessions_created;
static int s_num_dls_activity_records;
static ActivitySessionDataLoggingRecord s_dls_activity_records[100];

static void prv_reset_captured_dls_data(void) {
  s_num_dls_accel_records = 0;
  s_num_dls_activity_records = 0;
}

DataLoggingResult dls_log(DataLoggingSession *logging_session, const void *data,
                          uint32_t num_items) {
  if (logging_session == (DataLoggingSession *)DataLoggingSession_AccelSamples) {
    pbl_test_assert(s_dls_accel_samples_created);

    ActivityRawSamplesRecord *records = (ActivityRawSamplesRecord *)data;
    for (int i = 0; i < num_items; i++) {
      pbl_test_assert(s_num_dls_accel_records < PBL_ARRAY_SIZE(s_dls_accel_records));
      s_dls_accel_records[s_num_dls_accel_records++] = records[i];
    }

  } else if (logging_session == (DataLoggingSession *)DataLoggingSession_ActivitySessions) {
    pbl_test_assert(s_dls_activity_sessions_created);

    ActivitySessionDataLoggingRecord *records = (ActivitySessionDataLoggingRecord *)data;
    for (int i = 0; i < num_items; i++) {
      if (s_num_dls_activity_records >= 100) {
        pbl_test_assert(false);
      }
      pbl_test_assert(s_num_dls_activity_records < PBL_ARRAY_SIZE(s_dls_activity_records));
      s_dls_activity_records[s_num_dls_activity_records++] = records[i];
    }

  } else {
    return DATA_LOGGING_INVALID_PARAMS;
  }

  return DATA_LOGGING_SUCCESS;
}

DataLoggingSession *dls_create(uint32_t tag, DataLoggingItemType item_type, uint16_t item_size,
                               bool buffered, bool resume, const Uuid *uuid) {
  if (tag == DlsSystemTagActivityAccelSamples) {
    s_dls_accel_samples_created = true;
    pbl_test_assert_eq(item_size, sizeof(ActivityRawSamplesRecord));
    return (DataLoggingSession *)DataLoggingSession_AccelSamples;

  } else if (tag == DlsSystemTagActivitySession) {
    s_dls_activity_sessions_created = true;
    pbl_test_assert_eq(item_size, sizeof(ActivitySessionDataLoggingRecord));
    return (DataLoggingSession *)DataLoggingSession_ActivitySessions;

  } else {
    return nullptr;
  }
}

void dls_finish(DataLoggingSession *logging_session) {
  if (logging_session == (DataLoggingSession *)DataLoggingSession_AccelSamples) {
    s_dls_accel_samples_created = false;
  } else if (logging_session == (DataLoggingSession *)DataLoggingSession_ActivitySessions) {
    s_dls_activity_sessions_created = false;
  } else {
    pbl_test_assert(false);
  }
}

// =================================================================================
// Measurement logging stubs
ProtobufLogRef protobuf_log_hr_create(void) {
  return (ProtobufLogRef)1;
}

bool protobuf_log_session_delete(ProtobufLogRef session) {
  return true;
}

bool protobuf_log_hr_add_sample(ProtobufLogRef ref, time_t now_utc, uint8_t bpm, uint8_t confidence,
                                bool off_wrist) {
  return true;
}

uint8_t protobuf_log_hr_quality(uint8_t confidence, bool off_wrist) {
  return 0;
}

// =============================================================================================
// Assertion utilities
// --------------------------------------------------------------------------------------
static void prv_assert_equal_metric_history(ActivityMetric metric,
                                            const uint32_t expected[ACTIVITY_HISTORY_DAYS],
                                            char *file, int line) {
  int32_t actual[ACTIVITY_HISTORY_DAYS];
  activity_get_metric(metric, ACTIVITY_HISTORY_DAYS, actual);
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    ASSERT_EQUAL_I(actual[i], expected[i], file, line);
  }
}

#define ASSERT_EQUAL_METRIC_HISTORY(metric, expected) \
  prv_assert_equal_metric_history((metric), (expected), __FILE__, __LINE__)

// Assert that given number of activity sessions are present
static void prv_assert_num_activities(uint32_t num_expected, char *file, int line) {
  ActivitySession sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
  uint32_t num_sessions = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
  activity_get_sessions(&num_sessions, sessions);
  if (num_sessions != num_expected) {
    printf("Expected %" PRIu32 " activities, but found %" PRIu32 ".\n", num_expected, num_sessions);
  }
  if (num_sessions != num_expected) {
    pbl_test_fail_at(file, line, "wrong number of activities");
  }
}

// Assert that a particular step activity session is present in the sessions list
static void prv_assert_step_activity_present(ActivitySession *exp_session, char *file, int line) {
  ActivitySession sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
  uint32_t num_sessions = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
  activity_get_sessions(&num_sessions, sessions);
  for (int i = 0; i < num_sessions; i++) {
    if (sessions[i].type == exp_session->type && sessions[i].start_utc == exp_session->start_utc &&
        sessions[i].length_min == exp_session->length_min &&
        sessions[i].step_data.active_kcalories == exp_session->step_data.active_kcalories &&
        sessions[i].step_data.resting_kcalories == exp_session->step_data.resting_kcalories &&
        sessions[i].step_data.distance_meters == exp_session->step_data.distance_meters &&
        sessions[i].step_data.steps == exp_session->step_data.steps) {
      return;
    }
  }
  printf("\nFound activities:");
  for (int i = 0; i < num_sessions; i++) {
    printf("\nFound:       type: %d, start_utc: %d, len: %" PRIu16 ", steps: %" PRIu16
           ", "
           "rest_cal: %" PRIu32 ", active_cal: %" PRIu32 ", dist: %" PRIu32 " ",
           (int)sessions[i].type, (int)sessions[i].start_utc, sessions[i].length_min,
           sessions[i].step_data.steps, sessions[i].step_data.resting_kcalories,
           sessions[i].step_data.active_kcalories, sessions[i].step_data.distance_meters);
  }
  printf("\nLooking for: type: %d, start_utc: %d, len: %" PRIu16 ", steps: %" PRIu16
         ", "
         "rest_cal: %" PRIu32 ", active_cal: %" PRIu32 ", dist: %" PRIu32 " ",
         (int)exp_session->type, (int)exp_session->start_utc, exp_session->length_min,
         exp_session->step_data.steps, exp_session->step_data.resting_kcalories,
         exp_session->step_data.active_kcalories, exp_session->step_data.distance_meters);
  pbl_test_fail_at(file, line, "Missing activity record");
}

#define ASSERT_STEP_ACTIVITY_SESSION_PRESENT(session) \
  prv_assert_step_activity_present((session), __FILE__, __LINE__)

#define ASSERT_NUM_ACTIVITY_SESSIONS(num_sessions) \
  prv_assert_num_activities((num_sessions), __FILE__, __LINE__)

// =============================================================================================
// Activity algorithm stub
// For each accel sample that is fed in, it updates the metrics as follows:
//  x: increment step count by this much
//  y: sleep state
//

#define ALGORITHM_SAMPLING_RATE    ACCEL_SAMPLING_25HZ
#define TEST_ACTIVITY_MAX_SESSIONS 24
typedef struct {
  // Captured sessions
  ActivitySession sessions[TEST_ACTIVITY_MAX_SESSIONS];
  int num_sessions_created;
  time_t last_captured_utc;

  int sleep_current_container_idx; // >=0 if we have a container in progress
  ActivitySleepState sleep_state;  // Our current sleep state
} AlgorithmStateMinuteData;

typedef struct {
  uint16_t steps;

  // Captured sessions
  AlgorithmStateMinuteData minute_data;

  // Rate info
  uint16_t rate_last_steps;
  time_t rate_last_update_time;
  uint16_t rate_steps;
  uint32_t rate_elapsed_ms;

  time_t last_sleep_utc;

  uint8_t orientation;

} AlgorithmState;
static AlgorithmState s_test_alg_state;

bool activity_algorithm_init(AccelSamplingRate *sampling_rate) {
  *sampling_rate = ALGORITHM_SAMPLING_RATE;
  AlgorithmStateMinuteData minute_data = s_test_alg_state.minute_data;
  // Preserve the minute data from the last boot
  s_test_alg_state = (AlgorithmState){
    .minute_data = minute_data,
    .rate_last_update_time = pbl_realtime(),
  };

  return true;
}

// Call from unit tests to clear out the "minute data" that might have been left over
// from last time
static void prv_activity_algorithm_erase_minute_data(void) {
  s_test_alg_state.minute_data = (AlgorithmStateMinuteData){};
  s_test_alg_state.minute_data.sleep_current_container_idx = -1;
  s_test_alg_state.minute_data.sleep_state = ActivitySleepStateAwake;
}

void activity_algorithm_early_deinit(void) {
}

bool activity_algorithm_deinit(void) {
  return true;
}

void activity_algorithm_handle_accel(AccelRawData *data, uint32_t num_samples, uint64_t timestamp) {
  // For testing purposes, we'll use the x movement as the steps and y as the sleep state
  ActivitySleepState prior_state = s_test_alg_state.minute_data.sleep_state;
  time_t now_secs = pbl_realtime();
  s_test_alg_state.minute_data.last_captured_utc = now_secs;

  for (int i = 0; i < num_samples; i++) {
    s_test_alg_state.steps += data[i].x;
    s_test_alg_state.minute_data.sleep_state = data[i].y;

    // Update the length of the current sleep container if we have one
    if (s_test_alg_state.minute_data.sleep_current_container_idx >= 0) {
      pbl_test_assert(prior_state != ActivitySleepStateAwake);
      ActivitySession *session =
          &s_test_alg_state.minute_data
               .sessions[s_test_alg_state.minute_data.sleep_current_container_idx];
      session->length_min = PBL_DIV_ROUND_CLOSEST(now_secs - session->start_utc, PBL_SEC_PER_MIN);
      // Inform the activity service of the new state
      activity_sessions_prv_add_activity_session(session);
    }
    // If we were in restful sleep, update that session as well
    if (prior_state == ActivitySleepStateRestfulSleep) {
      pbl_test_assert(s_test_alg_state.minute_data.num_sessions_created > 0);
      ActivitySession *session =
          &s_test_alg_state.minute_data
               .sessions[s_test_alg_state.minute_data.num_sessions_created - 1];
      session->length_min = PBL_DIV_ROUND_CLOSEST(now_secs - session->start_utc, PBL_SEC_PER_MIN);
      // Inform the activity service of the new state
      activity_sessions_prv_add_activity_session(session);
    }

    if (s_test_alg_state.minute_data.sleep_state == prior_state) {
      // No change in state, continue
      continue;
    }

    switch (s_test_alg_state.minute_data.sleep_state) {
      // We are waking --------------------
      case ActivitySleepStateAwake:
        // End the container
        s_test_alg_state.minute_data.sleep_current_container_idx = -1;

        // Send all stored sleep sessions to the activity service now that sleep is over
        for (int i = 0; i < s_test_alg_state.minute_data.num_sessions_created; i++) {
          s_test_alg_state.minute_data.sessions[i].ongoing = false;
          activity_sessions_prv_add_activity_session(&s_test_alg_state.minute_data.sessions[i]);
        }
        s_test_alg_state.minute_data.num_sessions_created = 0;
        break;

      // We are entering light sleep ------------------
      case ActivitySleepStateLightSleep:
        // Start a light sleep session if we were awake before. If we were in restful sleep,
        // we should already have one
        if (prior_state == ActivitySleepStateAwake) {
          pbl_test_assert(s_test_alg_state.minute_data.num_sessions_created <
                          TEST_ACTIVITY_MAX_SESSIONS);
          pbl_test_assert(s_test_alg_state.minute_data.sleep_current_container_idx < 0);
          s_test_alg_state.minute_data.sleep_current_container_idx =
              s_test_alg_state.minute_data.num_sessions_created;
          s_test_alg_state.minute_data
              .sessions[s_test_alg_state.minute_data.num_sessions_created++] = (ActivitySession){
            .type = ActivitySessionType_Sleep,
            .start_utc = now_secs,
            .length_min = 0,
            .ongoing = true,
          };
        } else {
          // We were in restful sleep before, we should already have a container
          pbl_test_assert(s_test_alg_state.minute_data.sleep_current_container_idx >= 0);
        }
        break;

      // We are entering restful sleep ------------------
      case ActivitySleepStateRestfulSleep:
        // Start a container session if we don't have already
        if (s_test_alg_state.minute_data.sleep_current_container_idx < 0) {
          pbl_test_assert(s_test_alg_state.minute_data.num_sessions_created <
                          TEST_ACTIVITY_MAX_SESSIONS);
          s_test_alg_state.minute_data.sleep_current_container_idx =
              s_test_alg_state.minute_data.num_sessions_created;
          s_test_alg_state.minute_data
              .sessions[s_test_alg_state.minute_data.num_sessions_created++] = (ActivitySession){
            .type = ActivitySessionType_Sleep,
            .start_utc = now_secs,
            .length_min = 0,
            .ongoing = true,
          };
        }

        // Start a restful sleep session
        pbl_test_assert(s_test_alg_state.minute_data.num_sessions_created <
                        TEST_ACTIVITY_MAX_SESSIONS);
        s_test_alg_state.minute_data.sessions[s_test_alg_state.minute_data.num_sessions_created++] =
            (ActivitySession){
              .type = ActivitySessionType_RestfulSleep,
              .start_utc = now_secs,
              .length_min = 0,
              .ongoing = true,
        };
        break;

      case ActivitySleepStateUnknown:
        break;
    }

    prior_state = s_test_alg_state.minute_data.sleep_state;
  }

  // Update the rate info
  // The actual implementation only sends a rate update once every epoch (5 seconds), so
  // emulate that
  if ((now_secs - s_test_alg_state.rate_last_update_time) >= 5) {
    s_test_alg_state.rate_steps = s_test_alg_state.steps - s_test_alg_state.rate_last_steps;
    s_test_alg_state.rate_elapsed_ms =
        (now_secs - s_test_alg_state.rate_last_update_time) * PBL_MSEC_PER_SEC;

    s_test_alg_state.rate_last_update_time = now_secs;
    s_test_alg_state.rate_last_steps = s_test_alg_state.steps;
  }
}

bool activity_algorithm_set_user(uint32_t height_mm, uint32_t weight_g, ActivityGender gender,
                                 uint32_t age_years) {
  return true;
}

bool activity_algorithm_get_steps(uint32_t *steps) {
  *steps = s_test_alg_state.steps;
  return true;
}

bool activity_algorithm_get_step_rate(uint16_t *steps, uint32_t *elapsed_ms, time_t *end_sec) {
  *steps = s_test_alg_state.rate_steps;
  *elapsed_ms = s_test_alg_state.rate_elapsed_ms;
  *end_sec = s_test_alg_state.rate_last_update_time;
  return true;
}

bool activity_algorithm_metrics_changed_notification(void) {
  s_test_alg_state.steps = 0;
  s_test_alg_state.rate_last_steps = 0;
  s_test_alg_state.rate_last_update_time = pbl_realtime();
  return true;
}

bool activity_algorithm_get_sleep_sessions(time_t sleep_earliest_end_utc,
                                           time_t *last_processed_utc) {
  *last_processed_utc = s_test_alg_state.minute_data.last_captured_utc;
  for (uint32_t i = 0; i < s_test_alg_state.minute_data.num_sessions_created; i++) {
    ActivitySession *session = &s_test_alg_state.minute_data.sessions[i];
    int start_minute = time_util_get_minute_of_day(session->start_utc);
    PBL_LOG_DBG("Found session %d: start_min: %d, len_min: %" PRIu16 " ", session->type,
                start_minute, session->length_min);
    if (!activity_sessions_prv_is_sleep_activity(session->type)) {
      continue;
    }
    if (s_test_alg_state.minute_data.sessions[i].start_utc +
            (s_test_alg_state.minute_data.sessions[i].length_min * PBL_SEC_PER_MIN) <
        sleep_earliest_end_utc) {
      continue;
    }
    PBL_LOG_DBG("Returning session %d: start_min: %d, len_min: %" PRIu16 " ", session->type,
                start_minute, session->length_min);
    activity_sessions_prv_add_activity_session(&s_test_alg_state.minute_data.sessions[i]);
  }
  return true;
}

void activity_algorithm_post_process_sleep_sessions(uint16_t num_input_sessions,
                                                    ActivitySession *sessions) {
}

void activity_algorithm_minute_handler(time_t utc_sec, AlgMinuteRecord *record_out) {
  s_test_alg_state.last_sleep_utc = utc_sec;

  record_out->data.base.orientation = s_test_alg_state.orientation;
}

bool activity_algorithm_minute_file_info(bool compact_first, uint32_t *num_records,
                                         uint32_t *data_bytes, uint32_t *minutes) {
  *num_records = 0;
  *data_bytes = 0;
  *minutes = 0;
  return true;
}

bool activity_algorithm_test_fill_minute_file(void) {
  return true;
}

// We simulate the activity_algorithm_get_minute_history() call to return data that reflects
// that we record chunks of ALG_MINUTES_PER_RECORD minutes at a time. If we don't ask on a
// ALG_MINUTES_PER_RECORD minute boundary, we will have up to ALG_MINUTES_PER_RECORD minutes
// of data still unavailable before the current time. The data that we do return, we will set
// the number of steps equal to (% 255) of the timestamp of that minute.
bool activity_algorithm_get_minute_history(HealthMinuteData *minute_data, uint32_t *num_records,
                                           time_t *utc_start) {
  // Get the current time
  time_t now = pbl_realtime();

  // Get the minute index
  uint32_t minute_idx = now / PBL_SEC_PER_MIN;

  // Compute the timestamp of the end of the last record we would have available
  uint32_t last_minute_avail = minute_idx - (minute_idx % ALG_MINUTES_PER_FILE_RECORD);
  time_t last_second_available = last_minute_avail * PBL_SEC_PER_MIN;

  // Return the data now
  uint32_t num_records_requested = *num_records;

  // Start on the minute containing the requested time
  *utc_start -= *utc_start % PBL_SEC_PER_MIN;

  int num_records_returned;
  time_t record_start_time = *utc_start;
  for (num_records_returned = 0; num_records_returned < num_records_requested;
       num_records_returned++, record_start_time += PBL_SEC_PER_MIN) {
    if (record_start_time + PBL_SEC_PER_MIN > last_second_available) {
      // This record not available yet.
      break;
    }

    minute_data[num_records_returned] = (HealthMinuteData){
      .steps = record_start_time % 255,
    };
  }

  *num_records = num_records_returned;
  return true;
}

// Like activity_algorithm_get_minute_history() above, minutes still being written aren't
// available. The heart rate of each one we return is (% 200) of its timestamp, plus 1.
static int s_minute_heart_rate_calls;
bool activity_algorithm_get_minute_heart_rate(uint8_t *heart_rate_bpm, uint32_t num_minutes,
                                              time_t utc_start) {
  s_minute_heart_rate_calls++;
  const uint32_t minute_idx = pbl_realtime() / PBL_SEC_PER_MIN;
  const time_t last_second_available =
      (minute_idx - (minute_idx % ALG_MINUTES_PER_FILE_RECORD)) * PBL_SEC_PER_MIN;

  utc_start -= utc_start % PBL_SEC_PER_MIN;
  for (uint32_t i = 0; i < num_minutes; i++) {
    const time_t minute_utc = utc_start + i * PBL_SEC_PER_MIN;
    heart_rate_bpm[i] =
        (minute_utc + PBL_SEC_PER_MIN > last_second_available) ? 0 : (minute_utc % 200) + 1;
  }
  return true;
}

time_t activity_algorithm_get_last_sleep_utc(void) {
  return s_test_alg_state.last_sleep_utc;
}

bool activity_algorithm_test_send_fake_minute_data_dls_record(void) {
  return true;
}

// =========================================================================================
// Tests

// ---------------------------------------------------------------------------------------
// Feed in X seconds of data with the given statistics.
// The fake algorithm we plug in assumes that each accel sample contains the following:
// .x : the number of steps to increment by (either 0 or 1)
// .y : the current sleep state
// .z : 0
static void prv_feed_canned_accel_data(uint32_t num_sec, uint32_t steps_per_minute,
                                       ActivitySleepState sleep_state) {
  uint32_t num_steps = (steps_per_minute * num_sec + 30) / 60;
  uint32_t num_samples = num_sec * ALGORITHM_SAMPLING_RATE;
  uint32_t samples_per_step = 0;
  if (num_steps > 0) {
    samples_per_step = num_samples / num_steps;
  }
  int need_step_ctr = samples_per_step;

  uint64_t start_ms = pbl_realtime_ms();
  time_t utc_secs = (time_t)(start_ms / 1000U);
  uint64_t ms_per_sample = 1000 / ALGORITHM_SAMPLING_RATE;

  for (int i = 0; i < num_samples;) {
    AccelData accel_data[ALGORITHM_SAMPLING_RATE];

    for (int j = 0; j < ALGORITHM_SAMPLING_RATE; j++, i++) {
      need_step_ctr -= 1;
      accel_data[j] = (AccelData){
        .x = (num_steps > 0) && (need_step_ctr <= 0),
        .y = sleep_state,
        .z = 0,
        .timestamp = start_ms,
      };
      start_ms += ms_per_sample;
      if (need_step_ctr <= 0) {
        need_step_ctr = samples_per_step;
        if (num_steps > 0) {
          num_steps--;
        }
      }
    }

    fake_accel_service_invoke_callbacks(accel_data, ALGORITHM_SAMPLING_RATE);

    // Advance time
    fake_rtc_increment_time(1);
    fake_rtc_increment_ticks(PBL_TICK_HZ);

    // Is it time to call the minute callback?
    utc_secs += 1;
    if ((utc_secs % 60) == 0) {
      fake_cron_job_fire();
      fake_sys_work_callbacks_invoke_pending();
    }
  }
  PBL_ASSERTN(num_steps == 0);
}

// ---------------------------------------------------------------------------------------
// Feed in X seconds of raw data
static void prv_feed_raw_accel_data(AccelRawData *samples, uint32_t num_samples) {
  uint64_t start_ms = pbl_realtime_ms();
  time_t utc_secs = (time_t)(start_ms / 1000U);

  for (int i = 0; i < num_samples;) {
    AccelData accel_data[ALGORITHM_SAMPLING_RATE];

    int j;
    for (j = 0; j < ALGORITHM_SAMPLING_RATE && i < num_samples; j++, i++) {
      accel_data[j] = (AccelData){
        .x = samples[i].x,
        .y = samples[i].y,
        .z = samples[i].z,
        .did_vibrate = false,
        .timestamp = start_ms
      };
    }

    fake_accel_service_invoke_callbacks(accel_data, j);

    // Advance time
    fake_rtc_increment_time(1);
    fake_rtc_increment_ticks(PBL_TICK_HZ);

    // Is it time to call the minute callback?
    utc_secs += 1;
    if ((utc_secs % 60) == 0) {
      fake_cron_job_fire();
      fake_sys_work_callbacks_invoke_pending();
    }
  }
}

// --------------------------------------------------------------------------------
// Fast forward time, one minute at a time, calling all minute callbacks along the way.
// This does not feed in any accel data
static void prv_advance_by_days(uint32_t num_days) {
  for (int i = 0; i < num_days; i++) {
    // Advance time
    fake_rtc_increment_time(PBL_SEC_PER_DAY);
    fake_rtc_increment_ticks(PBL_TICK_HZ * PBL_SEC_PER_DAY);

    fake_cron_job_fire();
    fake_sys_work_callbacks_invoke_pending();
  }
}

// ---------------------------------------------------------------------------------------
// Uncompress data stored in the raw accel DLS records
static void prv_uncompress_captured_data(AccelRawData *data, uint32_t num_samples) {
  for (int i = 0; i < s_num_dls_accel_records; i++) {
    ActivityRawSamplesRecord *record = &s_dls_accel_records[i];

    // Verify the header info
    pbl_test_assert_eq(record->version, ACTIVITY_RAW_SAMPLES_VERSION);
    pbl_test_assert_eq(record->len, sizeof(ActivityRawSamplesRecord));
    if (i == 0) {
      pbl_test_assert(record->flags & ACTIVITY_RAW_SAMPLE_FLAG_FIRST_RECORD);
    } else {
      pbl_test_assert(!(record->flags & ACTIVITY_RAW_SAMPLE_FLAG_FIRST_RECORD));
    }
    if (i == s_num_dls_accel_records - 1) {
      pbl_test_assert(record->flags & ACTIVITY_RAW_SAMPLE_FLAG_LAST_RECORD);
    } else {
      pbl_test_assert(!(record->flags & ACTIVITY_RAW_SAMPLE_FLAG_LAST_RECORD));
    }

    // Uncompress the entries into samples
    uint32_t num_samples_seen = 0;
    for (int j = 0; j < record->num_entries; j++) {
      uint32_t encoded = record->entries[j];
      uint32_t run_size = ACTIVITY_RAW_SAMPLE_GET_RUN_SIZE(encoded);
      AccelRawData sample = (AccelRawData){
        .x = ACTIVITY_RAW_SAMPLE_GET_X(encoded),
        .y = ACTIVITY_RAW_SAMPLE_GET_Y(encoded),
        .z = ACTIVITY_RAW_SAMPLE_GET_Z(encoded),
      };
      while (run_size--) {
        pbl_test_assert(num_samples > 0);
        *data++ = sample;
        num_samples--;
        num_samples_seen++;
      }
    }
    pbl_test_assert_eq(num_samples_seen, record->num_samples);
  }
  pbl_test_assert_eq(num_samples, 0);
}

// ---------------------------------------------------------------------------------------
// Init and enable the activity service
static void prv_activity_init_and_set_enabled(bool enable) {
  activity_init();
  activity_set_enabled(enable);
  fake_sys_work_callbacks_invoke_pending();
}

// -----------------------------------------------------------------------------------------
// Fetch sleep sessions using the health_service API
static uint32_t s_health_sessions_count;
static uint32_t s_health_sessions_max;
static ActivitySession *s_health_sessions;
static time_t s_health_sessions_sleep_time;
static time_t s_health_sessions_awake_time;

static bool prv_activity_iterate_cb(HealthActivity activity, time_t time_start, time_t time_end,
                                    void *context) {
  if (s_health_sessions_count >= s_health_sessions_max) {
    return false;
  }

  // Update bed and awake time if appropriate
  if (activity == HealthActivitySleep) {
    if (s_health_sessions_sleep_time == 0) {
      s_health_sessions_sleep_time = time_start;
    }
    if ((s_health_sessions_awake_time == 0) || (time_end > s_health_sessions_awake_time)) {
      s_health_sessions_awake_time = time_end;
    }
  }

  char time_start_text[64];
  struct pbl_tm *local_tm = pbl_override_localtime(&time_start);
  pbl_strftime_r(time_start_text, sizeof(time_start_text), "%F %r", local_tm);

  char time_end_text[64];
  local_tm = pbl_override_localtime(&time_end);
  pbl_strftime_r(time_end_text, sizeof(time_end_text), "%F %r", local_tm);

  PBL_LOG_DBG("Got activity: %d %s to %s (%d min)", (int)activity, time_start_text, time_end_text,
              (int)((time_end - time_start) / PBL_SEC_PER_MIN));

  // Save the session info
  ActivitySessionType session_type = ActivitySessionType_Sleep;
  if (activity == HealthActivitySleep) {
    session_type = ActivitySessionType_Sleep;
  } else if (activity == HealthActivityRestfulSleep) {
    session_type = ActivitySessionType_RestfulSleep;
  } else {
    pbl_test_assert(false);
  }

  s_health_sessions[s_health_sessions_count] = (ActivitySession){
    .type = session_type,
    .start_utc = time_start,
    .length_min = PBL_DIV_ROUND_CLOSEST(time_end - time_start, PBL_SEC_PER_MIN),
  };
  s_health_sessions_count += 1;

  return true;
}

static void prv_sleep_sessions_using_health_service(uint32_t *session_entries,
                                                    ActivitySession *sessions,
                                                    HealthIterationDirection direction) {
  time_t now = pbl_realtime();
  s_health_sessions_count = 0;
  s_health_sessions_max = *session_entries;
  s_health_sessions = sessions;
  s_health_sessions_awake_time = 0;
  s_health_sessions_sleep_time = 0;
  health_service_activities_iterate(HealthActivityMaskAll, now - (2 * PBL_SEC_PER_DAY), now,
                                    direction, prv_activity_iterate_cb, nullptr);
  PBL_LOG_DBG("Found %" PRIu32 " activities", s_health_sessions_count);
  *session_entries = s_health_sessions_count;
}

static void prv_assert_equal_activity_and_health_sleep_sessions(int exp_num_sessions) {
  // Get the sleep sessions and make sure we get the expected ones
  stub_pebble_tasks_set_current(PebbleTask_App);
  uint32_t session_entries = 24;
  ActivitySession sessions[session_entries];
  activity_get_sessions(&session_entries, sessions);
  pbl_test_assert_eq(session_entries, exp_num_sessions);

  // Get the sleep sessions using the health API
  uint32_t health_session_entries = 24;
  ActivitySession health_sessions[session_entries];
  prv_sleep_sessions_using_health_service(&health_session_entries, health_sessions,
                                          HealthIterationDirectionFuture);
  pbl_test_assert_eq(health_session_entries, exp_num_sessions);

  for (int i = 0; i < exp_num_sessions; i++) {
    pbl_test_assert_eq(sessions[i].type, health_sessions[i].type);
    pbl_test_assert_eq(sessions[i].start_utc, health_sessions[i].start_utc);
    pbl_test_assert_eq(sessions[i].length_min, health_sessions[i].length_min);
  }
}

// =============================================================================================
// Start of unit tests
PBL_TEST_SETUP(activity) {
  prv_reset_health_events(nullptr);
  TimezoneInfo tz_info = {
    .tm_zone = "UTC",
    .tm_gmtoff = 0,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  struct pbl_tm time_tm = s_init_time_tm;
  time_t utc_sec = pbl_mktime(&time_tm);
  fake_rtc_init(100 /*initial_ticks*/, utc_sec);
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");

  prv_activity_algorithm_erase_minute_data();
  prv_activity_init_and_set_enabled(true);

  // Set default user settings
  activity_prefs_set_height_mm(ACTIVITY_DEFAULT_HEIGHT_MM);
  activity_prefs_set_weight_dag(ACTIVITY_DEFAULT_WEIGHT_DAG);
  activity_prefs_set_gender(ACTIVITY_DEFAULT_GENDER);
  activity_prefs_set_age_years(ACTIVITY_DEFAULT_AGE_YEARS);
}

// ---------------------------------------------------------------------------------------
PBL_TEST_TEARDOWN(activity) {
  s_sys_work_stalled = false;
  activity_stop_tracking();
  fake_sys_work_callbacks_invoke_pending();
}

// ---------------------------------------------------------------------------------------
// Test that we correctly initialize the history upon startup based on stored settings
PBL_TEST(activity, init_history) {
  uint32_t exp_resting_kcalories[ACTIVITY_HISTORY_DAYS];
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    if (i == 0) {
      exp_resting_kcalories[i] = s_exp_5pm_resting_kcalories;
    } else {
      exp_resting_kcalories[i] = s_exp_full_day_resting_kcalories;
    }
  }

  // Should start out with 0 in the history
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricDistanceMeters,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricSleepTotalSeconds,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricSleepRestfulSeconds,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricActiveKCalories,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricRestingKCalories, exp_resting_kcalories);

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Feed in 100 steps/min over 1 min, 1 minute of deep and 1 minute of light sleep
  prv_feed_canned_accel_data(60, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(60, 0, ActivitySleepStateLightSleep);
  prv_feed_canned_accel_data(60, 0, ActivitySleepStateRestfulSleep);

  // Put in a stepping activity
  time_t day_start = time_util_get_midnight_of(pbl_realtime());
  ActivitySession walk_activity = {
    .start_utc = day_start + 12 * PBL_SEC_PER_HOUR,
    .length_min = 120,
    .type = ActivitySessionType_Walk,
    .step_data = {
      .steps = 100,
      .active_kcalories = 200,
      .resting_kcalories = 300,
      .distance_meters = 400,
    },
  };
  activity_sessions_prv_add_activity_session(&walk_activity);

  // Capture the resting kcalories now, It is time dependent and we're not sure exactly which time
  // of day it will be saved to storage
  int32_t min_resting_kcalories;
  activity_get_metric(ActivityMetricRestingKCalories, 1, &min_resting_kcalories);

  // Wait long enough for our recompute sleep and periodic update logic to run.
  uint32_t wait_min = PBL_MAX(ACTIVITY_SESSION_UPDATE_MIN, ACTIVITY_SETTINGS_UPDATE_MIN);
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * wait_min, 0, ActivitySleepStateAwake);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){100, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){2 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepRestfulSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){1 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0, 0}));

  // Check that we have the expected # of activities
  ASSERT_NUM_ACTIVITY_SESSIONS(3); // 2 sleep sessions + 1 activity sessions
  ASSERT_STEP_ACTIVITY_SESSION_PRESENT(&walk_activity);

  // The expected resting calories
  int minutes_today = 17 * PBL_MIN_PER_HOUR + 3 + wait_min;
  const int exp_resting_kcalories_now =
      PBL_DIV_ROUND_CLOSEST(s_exp_full_day_resting_kcalories * minutes_today, PBL_MIN_PER_DAY);
  exp_resting_kcalories[0] = exp_resting_kcalories_now;
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricRestingKCalories, exp_resting_kcalories);

  // See what distance we walked
  int32_t exp_distance;
  activity_get_metric(ActivityMetricDistanceMeters, 1, &exp_distance);
  pbl_test_assert(exp_distance > 0);

  // Read the active calories
  int32_t exp_active_kcalories;
  activity_get_metric(ActivityMetricActiveKCalories, 1, &exp_active_kcalories);
  pbl_test_assert(exp_active_kcalories > 0);

  // If we init again, we should start out with the same metrics because we
  // would have retrieved them from settings
  prv_activity_init_and_set_enabled(true);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){100, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricDistanceMeters,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){exp_distance, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricActiveKCalories,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){exp_active_kcalories, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){2 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepRestfulSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){1 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0, 0}));

  // The actual resting calories must be in the range from min_resting_kcalories to
  // exp_resting_kcalories_now because we don't know at exactly which time settings were saved to
  // storage
  int32_t actual_resting_kcalories[ACTIVITY_HISTORY_DAYS];
  activity_get_metric(ActivityMetricRestingKCalories, ACTIVITY_HISTORY_DAYS,
                      actual_resting_kcalories);
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    if (i == 0) {
      pbl_test_assert(actual_resting_kcalories[i] >= min_resting_kcalories &&
                      actual_resting_kcalories[i] <= exp_resting_kcalories_now);
    } else {
      pbl_test_assert_eq(actual_resting_kcalories[i], exp_resting_kcalories[i]);
    }
  }

  // Make sure all of our activities persisted
  ASSERT_NUM_ACTIVITY_SESSIONS(3); // 2 sleep sessions + 1 activity sessions
  ASSERT_STEP_ACTIVITY_SESSION_PRESENT(&walk_activity);

  // Pretend that 24 hours has elapsed since we saved prefs. This should put both the step and
  // sleep history 1 day behind
  struct pbl_tm time_tm = s_init_time_tm;
  time_tm.tm_mday += 1;
  time_t utc_sec = pbl_mktime(&time_tm);
  pbl_realtime_set(utc_sec);
  prv_activity_init_and_set_enabled(true);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 100, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricDistanceMeters,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, exp_distance, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricActiveKCalories,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, exp_active_kcalories, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 2 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepRestfulSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 1 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0}));

  activity_get_metric(ActivityMetricRestingKCalories, ACTIVITY_HISTORY_DAYS,
                      actual_resting_kcalories);
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    if (i == 0) {
      pbl_test_assert_eq(actual_resting_kcalories[i], s_exp_5pm_resting_kcalories);
    } else if (i == 1) {
      pbl_test_assert(actual_resting_kcalories[i] >= min_resting_kcalories &&
                      actual_resting_kcalories[i] <= exp_resting_kcalories_now);
    } else {
      pbl_test_assert_eq(actual_resting_kcalories[i], exp_resting_kcalories[i]);
    }
  }
}

// ---------------------------------------------------------------------------------------
// Test that we correctly initialize the setting upon startup based on the stored settings file
PBL_TEST(activity, settings) {
  // Should start out with defaults
  uint16_t height_mm;
  uint16_t weight_dag;
  ActivityGender gender;
  uint8_t age_years;

  height_mm = activity_prefs_get_height_mm();
  pbl_test_assert_eq(height_mm, ACTIVITY_DEFAULT_HEIGHT_MM);
  weight_dag = activity_prefs_get_weight_dag();
  pbl_test_assert_eq(weight_dag, ACTIVITY_DEFAULT_WEIGHT_DAG);
  gender = activity_prefs_get_gender();
  pbl_test_assert_eq(gender, ACTIVITY_DEFAULT_GENDER);
  age_years = activity_prefs_get_age_years();
  pbl_test_assert_eq(age_years, ACTIVITY_DEFAULT_AGE_YEARS);

  // Set the settings, re-init, and make sure they stick
  height_mm += 10;
  weight_dag += 11;
  gender = ActivityGenderOther;
  age_years += 10;
  activity_prefs_set_height_mm(height_mm);
  activity_prefs_set_weight_dag(weight_dag);
  activity_prefs_set_gender(gender);
  activity_prefs_set_age_years(age_years);

  // Re-init
  prv_activity_init_and_set_enabled(true);

  // Check settings
  uint32_t value;
  value = activity_prefs_get_height_mm();
  pbl_test_assert_eq(height_mm, value);
  value = activity_prefs_get_weight_dag();
  pbl_test_assert_eq(weight_dag, value);
  value = activity_prefs_get_gender();
  pbl_test_assert_eq(gender, value);
  value = activity_prefs_get_age_years();
  pbl_test_assert_eq(age_years, value);

  // Reset settings
  activity_prefs_set_height_mm(ACTIVITY_DEFAULT_HEIGHT_MM);
  activity_prefs_set_weight_dag(ACTIVITY_DEFAULT_WEIGHT_DAG);
  activity_prefs_set_gender(ACTIVITY_DEFAULT_GENDER);
  activity_prefs_set_age_years(ACTIVITY_DEFAULT_AGE_YEARS);
}

// ---------------------------------------------------------------------------------------
// Test that our periodic minute callback correctly detects the midnight rollover
PBL_TEST(activity, day_rollover) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Feed in 100 steps/min over 1 min, 1 minute of deep and 1 minute of light sleep
  prv_feed_canned_accel_data(60, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(60, 0, ActivitySleepStateLightSleep);
  prv_feed_canned_accel_data(60, 0, ActivitySleepStateRestfulSleep);

  // Wait long enough for our recompute sleep logic to run.
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 0,
                             ActivitySleepStateAwake);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){100, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){2 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepRestfulSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){1 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0, 0}));

  // Expected resting calories
  uint32_t exp_resting_kcalories[ACTIVITY_HISTORY_DAYS];
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    if (i == 0) {
      // All tests start at 5pm, we we just entered 3 minutes of data.
      uint32_t minutes_today = 17 * PBL_MIN_PER_HOUR + 3 + ACTIVITY_SESSION_UPDATE_MIN;
      exp_resting_kcalories[i] =
          PBL_DIV_ROUND_CLOSEST(s_exp_full_day_resting_kcalories * minutes_today, PBL_MIN_PER_DAY);
    } else {
      exp_resting_kcalories[i] = s_exp_full_day_resting_kcalories;
    }
  }
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricRestingKCalories, exp_resting_kcalories);

  // Put in 2 activities, one of which should drop off on a new day because it's old and the
  // other which drop off because it is in the future (invalid)
  time_t day_start = time_util_get_midnight_of(pbl_realtime());
  ActivitySession old_activity = {
    .start_utc = day_start + 12 * PBL_SEC_PER_HOUR,
    .length_min = 120,
    .type = ActivitySessionType_Walk,
    .step_data = {
      .steps = 100,
      .active_kcalories = 200,
      .resting_kcalories = 300,
      .distance_meters = 400,
    },
  };
  ActivitySession new_activity = {
    .start_utc = day_start + 23 * PBL_SEC_PER_HOUR,
    .length_min = 120,
    .type = ActivitySessionType_Run,
    .step_data = {
      .steps = 1000,
      .active_kcalories = 300,
      .resting_kcalories = 400,
      .distance_meters = 500,
    },
  };
  activity_sessions_prv_add_activity_session(&old_activity);
  activity_sessions_prv_add_activity_session(&new_activity);
  ASSERT_NUM_ACTIVITY_SESSIONS(4); // 2 sleep sessions + 2 activity sessions
  ASSERT_STEP_ACTIVITY_SESSION_PRESENT(&old_activity);
  ASSERT_STEP_ACTIVITY_SESSION_PRESENT(&new_activity);

  // Wait long enough for our midnight rollover to occur. We init time at 5pm, so we need to wait
  // for at least 7 hours.
  const int minutes_till_midnight = (7 * PBL_MIN_PER_HOUR) - ACTIVITY_SESSION_UPDATE_MIN - 3;
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * (minutes_till_midnight + 1), 0,
                             ActivitySleepStateAwake);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 100, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 2 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepRestfulSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 1 * PBL_SEC_PER_MIN, 0, 0, 0, 0, 0}));
  for (int i = 0; i < ACTIVITY_HISTORY_DAYS; i++) {
    if (i == 0) {
      exp_resting_kcalories[i] = 1;
    } else if (i == 1) {
      exp_resting_kcalories[i] = PBL_DIV_ROUND_CLOSEST(
          s_exp_full_day_resting_kcalories * (PBL_MIN_PER_DAY - 1), PBL_MIN_PER_DAY);
    } else {
      exp_resting_kcalories[i] = s_exp_full_day_resting_kcalories;
    }
  }
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricRestingKCalories, exp_resting_kcalories);

  // Verify that the expired and invalid activity session have been removed
  ASSERT_NUM_ACTIVITY_SESSIONS(0);

  // Verify that we have the right history capacity
  uint32_t exp_history[ACTIVITY_HISTORY_DAYS];
  for (int i = 1; i < ACTIVITY_HISTORY_DAYS; i++) {
    memset(exp_history, 0, sizeof(exp_history));
    exp_history[i] = 100;
    ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount, exp_history);

    prv_advance_by_days(1);
  }
}

// ---------------------------------------------------------------------------------------
// Derived metrics like distance, calories, and walking minutes that are based on steps
PBL_TEST(activity, step_derived_metrics) {
  int32_t value;

  // All tests start at 5pm, which is 1020 minutes into the day
  const int k_minute_start = 1020;

  // Set the user's dimensions
  const int k_height_mm = 1630;
  activity_prefs_set_height_mm(k_height_mm);
  activity_prefs_set_weight_dag(6800);
  activity_prefs_set_gender(ActivityGenderFemale);
  activity_prefs_set_age_years(30);

  // The health_service calls expect to be in the app or worker task
  stub_pebble_tasks_set_current(PebbleTask_App);

  // Advance to a new day to give a chance for the new resting metabolism to be incorporated
  struct pbl_tm time_tm = s_init_time_tm;
  time_tm.tm_mday += 1;
  time_t utc_sec = pbl_mktime(&time_tm);
  pbl_realtime_set(utc_sec);
  prv_activity_init_and_set_enabled(true);

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // All tests start at 5pm, which is 1020 minutes into a 1440 minute day. The BMR for
  // the above user is 1388 kcalories per day, so we expect to get:
  //    1388 * 1020/1440 = 1023 kcalories
  activity_get_metric(ActivityMetricRestingKCalories, 1, &value);
  const int k_bmr_cal = 1388 * ACTIVITY_CALORIES_PER_KCAL;
  pbl_test_assert_eq(value, PBL_DIV_ROUND_CLOSEST(k_bmr_cal * k_minute_start / PBL_MIN_PER_DAY,
                                                  ACTIVITY_CALORIES_PER_KCAL));
  pbl_test_assert_eq(health_service_sum_today(HealthMetricRestingKCalories), value);

  // Feed in 100 steps/minute over 1 hour (walking rate)
  prv_feed_canned_accel_data(PBL_SEC_PER_HOUR, 100, ActivitySleepStateAwake);
  const int k_exp_steps = 100 * PBL_MIN_PER_HOUR;

  // Test the derived metrics
  activity_get_metric(ActivityMetricStepCount, 1, &value);
  pbl_test_assert_eq(value, k_exp_steps);
  pbl_test_assert_eq(health_service_sum_today(HealthMetricStepCount), k_exp_steps);

  activity_get_metric(ActivityMetricActiveSeconds, 1, &value);
  pbl_test_assert_eq(value, PBL_SEC_PER_HOUR);
  pbl_test_assert_eq(health_service_sum_today(HealthMetricActiveSeconds), PBL_SEC_PER_HOUR);

  activity_get_metric(ActivityMetricActiveKCalories, 1, &value);
  // The following determined from a known good commit
  int32_t exp_active_kcalories = 152;
  pbl_test_assert_eq(value, exp_active_kcalories);
  pbl_test_assert_eq(health_service_sum_today(HealthMetricActiveKCalories), exp_active_kcalories);

  // We now expect to get the following resting calories since we are now 1025 minutes into the day:
  const int exp_resting_calories =
      k_bmr_cal * (k_minute_start + PBL_MIN_PER_HOUR) / PBL_MIN_PER_DAY;
  activity_get_metric(ActivityMetricRestingKCalories, 1, &value);
  pbl_test_assert_eq(value,
                     PBL_DIV_ROUND_CLOSEST(exp_resting_calories, ACTIVITY_CALORIES_PER_KCAL));

  // Test that ActivityMetricStepMinutes responds correctly
  prv_feed_canned_accel_data(1 * PBL_SEC_PER_MIN, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(1 * PBL_SEC_PER_MIN, 10, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(1 * PBL_SEC_PER_MIN, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(1 * PBL_SEC_PER_MIN, 10, ActivitySleepStateAwake);
  activity_get_metric(ActivityMetricActiveSeconds, 1, &value);
  pbl_test_assert_eq(value, PBL_SEC_PER_HOUR + (2 * PBL_SEC_PER_MIN));
  pbl_test_assert_eq(health_service_sum_today(HealthMetricActiveSeconds),
                     PBL_SEC_PER_HOUR + (2 * PBL_SEC_PER_MIN));

  // ----------------------------------------------------------------------------------
  // Reset and try another case. Faster pace and taller person
  activity_stop_tracking();
  fake_sys_work_callbacks_invoke_pending();

  const int k_height_mm_2 = 1830;
  activity_prefs_set_height_mm(k_height_mm_2);
  activity_prefs_set_weight_dag(9100);
  activity_prefs_set_gender(ActivityGenderMale);
  activity_prefs_set_age_years(40);

  // Another day
  utc_sec += PBL_SEC_PER_DAY;
  pbl_realtime_set(utc_sec);
  prv_activity_init_and_set_enabled(true);

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // All tests start at 5pm, which is 1020 minutes into a 1440 minute day. The BMR for
  // the above user is 1859 kcalories per day, so we expect to get:
  //    1859 * 1020/1440 = 1328 kcalories
  activity_get_metric(ActivityMetricRestingKCalories, 1, &value);
  const int k_bmr_cal_2 = 1859 * ACTIVITY_CALORIES_PER_KCAL;
  pbl_test_assert_eq(value, PBL_DIV_ROUND_CLOSEST(k_bmr_cal_2 * k_minute_start / PBL_MIN_PER_DAY,
                                                  ACTIVITY_CALORIES_PER_KCAL));

  // Feed in 125 steps/minute over 60 minutes
  prv_feed_canned_accel_data(60 * PBL_SEC_PER_MIN, 125, ActivitySleepStateAwake);
  const int k_exp_steps_2 = 125 * PBL_MIN_PER_HOUR;

  // Test the derived metrics
  activity_get_metric(ActivityMetricActiveSeconds, 1, &value);
  pbl_test_assert_eq(value, PBL_SEC_PER_HOUR);

  activity_get_metric(ActivityMetricStepCount, 1, &value);
  pbl_test_assert_eq(value, k_exp_steps_2);

  activity_get_metric(ActivityMetricActiveKCalories, 1, &value);
  // The following determined from a known good commit
  int32_t exp_active_kcalories_2 = 486;
  pbl_test_assert_eq(value, exp_active_kcalories_2);

  // We now expect to get the following resting calories
  const int exp_resting_calories_2 =
      k_bmr_cal_2 * (k_minute_start + PBL_MIN_PER_HOUR) / PBL_MIN_PER_DAY;
  activity_get_metric(ActivityMetricRestingKCalories, 1, &value);
  pbl_test_assert_eq(value,
                     PBL_DIV_ROUND_CLOSEST(exp_resting_calories_2, ACTIVITY_CALORIES_PER_KCAL));
}

// ---------------------------------------------------------------------------------------
// Test derived metrics based on sleep data
PBL_TEST(activity, sleep_derived_metrics) {
  int32_t value;

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // All of our tests start at 5pm. Let's enter a sleep cycle where the user gets into bed
  // at 10pm, takes 30 minutes to fall asleep, and wakes up at 6am.

  // Light walking, 50 steps/minute, until 10pm
  prv_feed_canned_accel_data(5 * PBL_SEC_PER_HOUR, 50, ActivitySleepStateAwake);

  // Falling asleep for 30 minutes
  prv_feed_canned_accel_data(30 * PBL_SEC_PER_MIN, 5, ActivitySleepStateAwake);

  // Starting at 10:30pm: 2 Cycles of light (60 min), deep (50 min), awake (10 min)
  for (int i = 0; i < 2; i++) {
    prv_feed_canned_accel_data(60 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);
    activity_get_metric(ActivityMetricSleepState, 1, &value);
    pbl_test_assert_eq(value, ActivitySleepStateLightSleep);

    prv_feed_canned_accel_data(50 * PBL_SEC_PER_MIN, 0, ActivitySleepStateRestfulSleep);
    activity_get_metric(ActivityMetricSleepState, 1, &value);
    pbl_test_assert_eq(value, ActivitySleepStateRestfulSleep);

    prv_feed_canned_accel_data(10 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);
  }

  // 30 minute "morning walk" 4 hours later at 2:30am
  prv_feed_canned_accel_data(30 * PBL_SEC_PER_MIN, 50, ActivitySleepStateAwake);
  activity_get_metric(ActivityMetricSleepState, 1, &value);
  pbl_test_assert_eq(value, ActivitySleepStateAwake);
  pbl_test_assert_eq(health_service_peek_current_activities(), HealthActivityNone);

  int exp_value = 22 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN; // 10:30pm in minutes
  activity_get_metric(ActivityMetricSleepEnterAtSeconds, 1, &value);
  pbl_test_assert_eq(value, exp_value);

  activity_get_metric(ActivityMetricSleepStateSeconds, 1, &value);
  // Ideally it would show 40 minutes, but we only sample once every ACTIVITY_SESSION_UPDATE_MIN
  // minutes
  pbl_test_assert(value <= 40 * PBL_SEC_PER_MIN &&
                  value >= (40 - ACTIVITY_SESSION_UPDATE_MIN) * PBL_SEC_PER_MIN);

  // Verify the root metrics. Since we also verify these using the health_service api, set
  // the task to the app task now
  stub_pebble_tasks_set_current(PebbleTask_App);
  activity_get_metric(ActivityMetricSleepTotalSeconds, 1, &value);
  pbl_test_assert_eq(value, 220 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(health_service_sum_today(HealthMetricSleepSeconds), 220 * PBL_SEC_PER_MIN);

  activity_get_metric(ActivityMetricSleepRestfulSeconds, 1, &value);
  pbl_test_assert_eq(value, 100 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(health_service_sum_today(HealthMetricSleepRestfulSeconds),
                     100 * PBL_SEC_PER_MIN);

  activity_get_metric(ActivityMetricSleepExitAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 2 * PBL_SEC_PER_HOUR + 20 * PBL_SEC_PER_MIN
                     /* 2:20am in minutes */);
}

// ---------------------------------------------------------------------------------------
// A sleep state restored without its sleep session (lost across a reboot) must not stick
PBL_TEST(activity, sleep_state_without_session) {
  int32_t value;

  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  activity_private_state()->sleep_data.cur_state = ActivitySleepStateRestfulSleep;
  activity_private_state()->sleep_data.cur_state_elapsed_minutes = 30;

  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 50,
                             ActivitySleepStateAwake);

  activity_get_metric(ActivityMetricSleepState, 1, &value);
  pbl_test_assert_eq(value, ActivitySleepStateAwake);
  activity_get_metric(ActivityMetricSleepStateSeconds, 1, &value);
  pbl_test_assert_eq(value, 0);
  pbl_test_assert_eq(health_service_peek_current_activities(), HealthActivityNone);
}

// ---------------------------------------------------------------------------------------
// Deleting the only (ongoing) sleep session must clear the sleep totals
PBL_TEST(activity, sleep_totals_cleared_on_session_delete) {
  int32_t value;

  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  prv_feed_canned_accel_data(150 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);
  activity_get_metric(ActivityMetricSleepTotalSeconds, 1, &value);
  pbl_test_assert(value > 0);

  // The algorithm rejects the ongoing session, e.g. because the watch was not worn
  ActivitySession session = s_test_alg_state.minute_data.sessions[0];
  prv_activity_algorithm_erase_minute_data();
  activity_sessions_prv_delete_activity_session(&session);

  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 0,
                             ActivitySleepStateAwake);

  activity_get_metric(ActivityMetricSleepTotalSeconds, 1, &value);
  pbl_test_assert_eq(value, 0);
  activity_get_metric(ActivityMetricSleepEnterAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 0);
  activity_get_metric(ActivityMetricSleepExitAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 0);
}

// ---------------------------------------------------------------------------------------
// Test that sleep sessions get registered in the correct day
PBL_TEST(activity, sleep_history) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // All of our tests start at 5pm. Let's enter a sleep cycle where the user has a sleep session
  // before the cut-off for the new day
  // Light walking, 50 steps/minute, until 6pm
  prv_feed_canned_accel_data(1 * PBL_SEC_PER_HOUR, 50, ActivitySleepStateAwake);

  // 2.5 hours of sleep, put's us at 8:30pm. The cut-off for the next day is
  // ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY, currently set for 9pm so this session should be
  // registered for today
  prv_feed_canned_accel_data(150 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);

  // Awake for 30 minutes which puts us at 9pm.
  prv_feed_canned_accel_data(30 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);

  // Another 2 hour sleep session starting at 9pm. This will leave us at 11pm. Since this
  // session ends after the the cutoff, it should be registered for the next day
  prv_feed_canned_accel_data(120 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);

  // Awake for 2 hours which puts us at 1am
  prv_feed_canned_accel_data(120 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);

  // Now if we get sleep history, we should have 2.5 hours yesterday, and 2 hours today
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){120 * PBL_SEC_PER_MIN, 150 * PBL_SEC_PER_MIN}));

  // Another 2 hour sleep session starting at 1am. This will leave us at 3am.
  prv_feed_canned_accel_data(120 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);

  // Awake for 1 hour which puts us at 4am
  prv_feed_canned_accel_data(60 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);

  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){240 * PBL_SEC_PER_MIN, 150 * PBL_SEC_PER_MIN}));
}

// ---------------------------------------------------------------------------------------
// Test raw sample capturing
PBL_TEST(activity, raw_sample_collection) {
  bool enabled;
  uint32_t session_id;
  uint32_t num_samples;
  uint32_t seconds;

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // ---------------------------------------------------------------------------------------
  // Feed in some raw samples where every sample is unique
  {
    prv_reset_captured_dls_data();
    activity_raw_sample_collection(true, false, &enabled, &session_id, &num_samples, &seconds);
    pbl_test_assert(enabled);
    pbl_test_assert_eq(num_samples, 0);

    // Feed in 510 values to test entire dynamic range
    const int k_raw_samples = 510;
    AccelRawData raw_data[k_raw_samples];
    for (int i = 0; i < k_raw_samples; i++) {
      // We store multiples of 8 because the compression algorithm divides by 8.
      raw_data[i].x = i * 8;
      raw_data[i].y = -i * 8;
      raw_data[i].z = (i + 1) * 8;
    }
    prv_feed_raw_accel_data(raw_data, k_raw_samples);

    // Stop collection
    activity_raw_sample_collection(false, true, &enabled, &session_id, &num_samples, &seconds);
    pbl_test_assert(!enabled);
    pbl_test_assert_eq(num_samples, k_raw_samples);
    pbl_test_assert_eq(seconds, PBL_DIV_ROUND_UP(k_raw_samples, ALGORITHM_SAMPLING_RATE));

    // Verify the collected data
    AccelRawData captured_data[k_raw_samples];
    prv_uncompress_captured_data(captured_data, k_raw_samples);
    pbl_test_assert_mem_eq(raw_data, captured_data, k_raw_samples * sizeof(AccelRawData));
  }

  // ---------------------------------------------------------------------------------------
  // Feed in some raw samples with some runs
  {
    prv_reset_captured_dls_data();
    activity_raw_sample_collection(true, false, &enabled, &session_id, &num_samples, &seconds);
    pbl_test_assert(enabled);
    pbl_test_assert_eq(num_samples, 0);

    // Feed in 510 values to test entire dynamic range
    const int k_raw_samples = 510;
    AccelRawData raw_data[k_raw_samples];
    int value = 0;
    for (int i = 0; i < k_raw_samples; i++) {
      // We store multiples of 8 because the compression algorithm divides by 8.
      raw_data[i].x = value * 8;
      raw_data[i].y = -value * 8;
      raw_data[i].z = (value + 1) * 8;
      if ((i % 7) == 0) {
        value += 1;
      }
    }
    prv_feed_raw_accel_data(raw_data, k_raw_samples);

    // Stop collection
    activity_raw_sample_collection(false, true, &enabled, &session_id, &num_samples, &seconds);
    pbl_test_assert(!enabled);
    pbl_test_assert_eq(num_samples, k_raw_samples);
    pbl_test_assert_eq(seconds, PBL_DIV_ROUND_UP(k_raw_samples, ALGORITHM_SAMPLING_RATE));

    // Verify the collected data
    AccelRawData captured_data[k_raw_samples];
    prv_uncompress_captured_data(captured_data, k_raw_samples);
    pbl_test_assert_mem_eq(raw_data, captured_data, k_raw_samples * sizeof(AccelRawData));
  }
}

// ---------------------------------------------------------------------------------------
// Test getting the sleep sessions
PBL_TEST(activity, get_sleep_sessions) {
  int32_t value;

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Light walking, 50 steps/minute, until 10pm
  prv_feed_canned_accel_data(5 * PBL_SEC_PER_HOUR, 50, ActivitySleepStateAwake);

  // Falling asleep for 30 minutes
  prv_feed_canned_accel_data(30 * PBL_SEC_PER_MIN, 5, ActivitySleepStateAwake);

  // Starting at 10:30pm: 2 Cycles of light (60 min), deep (50 min), awake (10 min)
  for (int i = 0; i < 2; i++) {
    prv_feed_canned_accel_data(60 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);

    prv_feed_canned_accel_data(50 * PBL_SEC_PER_MIN, 0, ActivitySleepStateRestfulSleep);

    prv_feed_canned_accel_data(10 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);
  }

  // 30 minute "morning walk" 4 hours later at 2:30am
  prv_feed_canned_accel_data(30 * PBL_SEC_PER_MIN, 50, ActivitySleepStateAwake);
  activity_get_metric(ActivityMetricSleepState, 1, &value);
  pbl_test_assert_eq(value, ActivitySleepStateAwake);

  // Assert that we got the same sleep sessions using the activity service as we do using
  // the health API
  prv_assert_equal_activity_and_health_sleep_sessions(4);
}

// ---------------------------------------------------------------------------------------
// Test getting the minute history
PBL_TEST(activity, get_minute_history) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  const uint32_t exp_num_records = 10;
  HealthMinuteData minutes[exp_num_records];

  // The last ALG_MINUTES_PER_RECORD of minutes may not be available yet, so start
  // well enough before that
  time_t utc_start = pbl_realtime() - ((ALG_MINUTES_PER_FILE_RECORD * 2) * PBL_SEC_PER_MIN);
  const time_t exp_utc_start = utc_start;

  stub_pebble_tasks_set_current(PebbleTask_App);
  uint32_t num_records = exp_num_records;
  activity_get_minute_history(minutes, &num_records, &utc_start);
  pbl_test_assert_eq(num_records, exp_num_records);
  pbl_test_assert_eq(utc_start, exp_utc_start);
  pbl_test_assert_eq(minutes[0].steps, exp_utc_start % 255);

  // ---------------------------------------------------------------------------------------
  // Once a minute, retrieve the last ALG_MINUTES_PER_RECORD minutes of data. We should
  // get 1 fewer record each time because we know that the activity algorithm code only
  // writes a new minute data record once every ALG_MINUTES_PER_RECORD minutes.

  // Start on a ALG_MINUTES_PER_RECORD minute boundary so that we know we have
  // ALG_MINUTES_PER_RECORD records available up to the current time
  struct pbl_tm start_tm = {
    // Jan 1, 2015, 5am
    .tm_hour = 5,
    .tm_mday = 1,
    .tm_mon = 0,
    .tm_year = 115
  };
  time_t utc_sec = pbl_mktime(&start_tm);
  pbl_realtime_set(utc_sec);

  time_t oldest_to_fetch = pbl_realtime() - (ALG_MINUTES_PER_FILE_RECORD * PBL_SEC_PER_MIN);
  for (int i = 0; i < ALG_MINUTES_PER_FILE_RECORD; i++) {
    // Ask for the last ALG_MINUTES_PER_RECORD minutes of data
    num_records = ALG_MINUTES_PER_FILE_RECORD;
    time_t start_time = oldest_to_fetch + (i * PBL_SEC_PER_MIN);
    time_t end_time = utc_sec;
    HealthMinuteData received_records[ALG_MINUTES_PER_FILE_RECORD];
    num_records =
        health_service_get_minute_history(received_records, num_records, &start_time, &end_time);

    pbl_test_assert_eq(num_records, ALG_MINUTES_PER_FILE_RECORD - i);
    pbl_test_assert_eq(start_time, oldest_to_fetch + (i * PBL_SEC_PER_MIN));

    printf("\nReceived %d minute records", (int)num_records);
    for (int j = 0; j < num_records; j++) {
      printf("\nRecord:%d, steps: %d", j, (int)received_records[j].steps);
    }

    // Verify the contents of the records
    for (int j = 0; j < num_records; j++) {
      pbl_test_assert_eq(received_records[j].steps, (start_time + (j * PBL_SEC_PER_MIN)) % 255);
    }

    // Advance another minute.
    pbl_realtime_set(utc_sec + (i * PBL_SEC_PER_MIN));
  }
}

// ---------------------------------------------------------------------------------------
PBL_TEST(activity, get_minute_history_pagination) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();
  stub_pebble_tasks_set_current(PebbleTask_App);

  HealthMinuteData page[61];
  time_t base = pbl_realtime() - (64 + 2 * ALG_MINUTES_PER_FILE_RECORD) * PBL_SEC_PER_MIN;
  base -= base % PBL_SEC_PER_MIN;
  const int offsets[] = {0, 1, 59};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(offsets); i++) {
    time_t start = base + offsets[i];
    const time_t limit = base + 63 * PBL_SEC_PER_MIN + offsets[i];
    time_t end = limit;
    uint32_t count = health_service_get_minute_history(page, PBL_ARRAY_SIZE(page), &start, &end);
    pbl_test_assert_eq(count, 61);
    pbl_test_assert_eq(start, base);
    pbl_test_assert_eq(end, base + 61 * PBL_SEC_PER_MIN);
    for (uint32_t j = 0; j < count; j++) {
      pbl_test_assert_eq(page[j].steps, (base + j * PBL_SEC_PER_MIN) % 255);
    }

    start = end;
    end = limit;
    count = health_service_get_minute_history(page, PBL_ARRAY_SIZE(page), &start, &end);
    pbl_test_assert_eq(count, offsets[i] ? 3 : 2);
    pbl_test_assert_eq(start, base + 61 * PBL_SEC_PER_MIN);
    pbl_test_assert_eq(end, base + (61 + count) * PBL_SEC_PER_MIN);
    for (uint32_t j = 0; j < count; j++) {
      pbl_test_assert_eq(page[j].steps, (base + (61 + j) * PBL_SEC_PER_MIN) % 255);
    }
  }
}

// ---------------------------------------------------------------------------------------
// Requests larger than one kernel chunk are returned in full and in order
PBL_TEST(activity, get_minute_history_chunked) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  const uint32_t exp_num_records = 150;
  HealthMinuteData minutes[exp_num_records];

  time_t utc_start =
      pbl_realtime() - (exp_num_records + ALG_MINUTES_PER_FILE_RECORD * 2) * PBL_SEC_PER_MIN;
  utc_start -= utc_start % PBL_SEC_PER_MIN;
  const time_t exp_utc_start = utc_start;

  stub_pebble_tasks_set_current(PebbleTask_App);
  uint32_t num_records = exp_num_records;
  pbl_test_assert(activity_get_minute_history(minutes, &num_records, &utc_start));
  pbl_test_assert_eq(num_records, exp_num_records);
  pbl_test_assert_eq(utc_start, exp_utc_start);
  for (uint32_t i = 0; i < num_records; i++) {
    pbl_test_assert_eq(minutes[i].steps, (exp_utc_start + i * PBL_SEC_PER_MIN) % 255);
  }
}

// ---------------------------------------------------------------------------------------
// SysWorkq must not write into the caller's buffers after the caller timed out
PBL_TEST(activity, get_minute_history_timeout) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  HealthMinuteData minutes[10];
  memset(minutes, 0xA5, sizeof(minutes));
  HealthMinuteData exp_minutes[10];
  memset(exp_minutes, 0xA5, sizeof(exp_minutes));

  time_t utc_start = pbl_realtime() - ((ALG_MINUTES_PER_FILE_RECORD * 2) * PBL_SEC_PER_MIN);

  stub_pebble_tasks_set_current(PebbleTask_App);
  s_sys_work_stalled = true;
  uint32_t num_records = PBL_ARRAY_SIZE(minutes);
  pbl_test_assert(!activity_get_minute_history(minutes, &num_records, &utc_start));
  pbl_test_assert_eq(num_records, 0);
  pbl_test_assert_eq(utc_start, 0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  s_sys_work_stalled = false;
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_mem_eq(minutes, exp_minutes, sizeof(minutes));
}

// ---------------------------------------------------------------------------------------
// A whole day of heart rates comes back from a single request, unavailable minutes as 0
PBL_TEST(activity, get_minute_heart_rate) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  const uint32_t num_minutes = PBL_MIN_PER_DAY;
  uint8_t bpm[num_minutes];
  memset(bpm, 0xA5, sizeof(bpm));
  const time_t now = pbl_realtime();
  const time_t utc_start = now - (now % PBL_SEC_PER_MIN) - (num_minutes - 1) * PBL_SEC_PER_MIN;

  stub_pebble_tasks_set_current(PebbleTask_App);
  s_minute_heart_rate_calls = 0;
  pbl_test_assert(activity_get_minute_heart_rate(bpm, num_minutes, utc_start));
  pbl_test_assert_eq(s_minute_heart_rate_calls, 1);
  for (uint32_t i = 0; i < num_minutes - (ALG_MINUTES_PER_FILE_RECORD * 2); i++) {
    pbl_test_assert_eq(bpm[i], ((utc_start + i * PBL_SEC_PER_MIN) % 200) + 1);
  }
  pbl_test_assert_eq(bpm[num_minutes - 1], 0);
}

// ---------------------------------------------------------------------------------------
// Requests too large to fill in a bounded kernel buffer are refused
PBL_TEST(activity, get_minute_heart_rate_too_long) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  static uint8_t bpm[ACTIVITY_MINUTE_HEART_RATE_MAX_MINUTES + 1];
  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(!activity_get_minute_heart_rate(bpm, PBL_ARRAY_SIZE(bpm), pbl_realtime()));
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
}

// ---------------------------------------------------------------------------------------
// SysWorkq must not write into the caller's buffer after the caller timed out
PBL_TEST(activity, get_minute_heart_rate_timeout) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  uint8_t bpm[10];
  memset(bpm, 0xA5, sizeof(bpm));
  uint8_t exp_bpm[10];
  memset(exp_bpm, 0xA5, sizeof(exp_bpm));

  stub_pebble_tasks_set_current(PebbleTask_App);
  s_sys_work_stalled = true;
  pbl_test_assert(!activity_get_minute_heart_rate(bpm, PBL_ARRAY_SIZE(bpm), pbl_realtime()));
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  s_sys_work_stalled = false;
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_mem_eq(bpm, exp_bpm, sizeof(bpm));
}

// Used by the test_activity__step_averages() method to figure out what steps/min we should
// feed in for the given 15-minute time slot
int prv_expected_steps_per_min(int slot, int multiplier) {
  if (multiplier == 1) {
    // The slot % 50 was chosen so that the total # of steps per day does not exceed 2^16
    return ((slot % 50) + 1);
  } else if (multiplier == 2) {
    // The slot % 30 was chosen so that the total # of steps per day does not exceed 2^16
    return 2 * ((slot % 30) + 1);
  } else {
    pbl_test_assert(false);
    return 0;
  }
}

// ------------------------------------------------------------------------------------
// Verify that the settings are what we expected from prv_save_known_settings()
void prv_assert_known_settings(void) {
  struct pbl_tm time_tm = s_init_time_tm;
  time_t utc_sec = pbl_mktime(&time_tm);
  pbl_realtime_set(utc_sec);

  prv_activity_init_and_set_enabled(true);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){300, 200, 100, 0, 0, 0, 0}));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepTotalSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){
        6 * PBL_SEC_PER_MIN, 4 * PBL_SEC_PER_MIN, 2 * PBL_SEC_PER_MIN, 0, 0, 0, 0
      }));
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricSleepRestfulSeconds,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){
        3 * PBL_SEC_PER_MIN, 2 * PBL_SEC_PER_MIN, 1 * PBL_SEC_PER_MIN, 0, 0, 0, 0
      }));
}

// --------------------------------------------------------------------------------------
// Save the current settings file format with known data to the local file system so that it can
// be checked in and used for migration tests.
[[maybe_unused]] static void prv_save_known_settings_file(const char *filename) {
  // Let's include 3 days of history by start at s_init_time_tm - 3 days
  struct pbl_tm time_tm = s_init_time_tm;
  time_t utc_sec = pbl_mktime(&time_tm);
  utc_sec -= 2 * PBL_SEC_PER_DAY;
  pbl_realtime_set(utc_sec);

  prv_activity_init_and_set_enabled(true);
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Feed in 100 steps/min over 1 min, 1 minute of deep and 1 minute of light sleep
  prv_feed_canned_accel_data(60, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(60, 0, ActivitySleepStateRestfulSleep);
  prv_feed_canned_accel_data(60, 0, ActivitySleepStateLightSleep);

  // Wait long enough for our recompute sleep logic to run.
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 0,
                             ActivitySleepStateAwake);

  // Advance to next day
  prv_feed_canned_accel_data(PBL_SEC_PER_HOUR * 24, 0, ActivitySleepStateAwake);

  // Feed in 100 steps/min over 2 min, 2 minute of deep and 2 minute of light sleep
  prv_feed_canned_accel_data(120, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(120, 0, ActivitySleepStateRestfulSleep);
  prv_feed_canned_accel_data(120, 0, ActivitySleepStateLightSleep);

  // Wait long enough for our recompute sleep logic to run.
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 0,
                             ActivitySleepStateAwake);

  // Advance to next day
  prv_feed_canned_accel_data(PBL_SEC_PER_HOUR * 24, 0, ActivitySleepStateAwake);

  // Feed in 100 steps/min over 3 min, 3 minute of deep and 3 minute of light sleep
  prv_feed_canned_accel_data(180, 100, ActivitySleepStateAwake);
  prv_feed_canned_accel_data(180, 0, ActivitySleepStateRestfulSleep);
  prv_feed_canned_accel_data(180, 0, ActivitySleepStateLightSleep);

  // Wait long enough for our recompute sleep logic to run.
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 0,
                             ActivitySleepStateAwake);

  // Make sure they are what we expected
  prv_assert_known_settings();

  // Extract activity settings file from PFS and save to the local file system
  char out_path[strlen(PBL_TEST_FIXTURE_PATH) + strlen(ACTIVITY_FIXTURE_PATH) + strlen(filename) +
                3];
  snprintf(out_path, sizeof(out_path), "%s/%s/%s", PBL_TEST_FIXTURE_PATH, ACTIVITY_FIXTURE_PATH,
           filename);

  // Open and read the settings file from PFS
  struct pbl_fs_file pfs_file;
  pbl_test_assert_eq(pbl_fs_open(&pfs_file, ACTIVITY_SETTINGS_FILE_NAME, PBL_FS_O_READ), 0);
  size_t size = pbl_fs_size(&pfs_file);
  uint8_t *buf = malloc(size);
  pbl_test_assert(buf != nullptr);
  pbl_test_assert(pbl_fs_read(&pfs_file, buf, size) == size);
  pbl_fs_close(&pfs_file);

  // Save it to the local file system
  FILE *file = fopen(out_path, "wb");
  pbl_test_assert(file != nullptr);
  pbl_test_assert_eq(fwrite(buf, size, 1, file), 1);
  fclose(file);
  free(buf);

  printf("\nSaved current settings file to %s", out_path);
}

// ---------------------------------------------------------------------------------------
// Create the settings file in PFS from a file saved in the local file system
static void prv_load_settings_file_onto_pfs(const char *filename, const char *pfs_name) {
  char
      in_path[strlen(PBL_TEST_FIXTURE_PATH) + strlen(ACTIVITY_FIXTURE_PATH) + strlen(filename) + 3];
  snprintf(in_path, sizeof(in_path), "%s/%s/%s", PBL_TEST_FIXTURE_PATH, ACTIVITY_FIXTURE_PATH,
           filename);

  // check that file exists and fits in buffer
  struct stat st;
  pbl_test_assert(stat(in_path, &st) == 0);

  FILE *file = fopen(in_path, "r");
  pbl_test_assert(file);

  uint8_t buf[st.st_size];
  // copy file to fake flash storage
  pbl_test_assert(fread(buf, 1, st.st_size, file) > 0);

  pbl_fs_unlink(pfs_name);
  struct pbl_fs_file pfs_file;
  pbl_test_assert_eq(fake_pfs_create(&pfs_file, pfs_name, st.st_size), 0);
  int bytes_written = pbl_fs_write(&pfs_file, buf, st.st_size);
  pbl_test_assert(st.st_size == bytes_written);
  pbl_fs_close(&pfs_file);
}

// ---------------------------------------------------------------------------------------
// Test that we correctly migrate older versions of activity settings files
PBL_TEST(activity, migrate_settings) {
  // Uncomment this call to prv_save_known_settings_file() in order to save the current version
  // of settings to the fixture directory. After doing this, you will need to git add it and modify
  // this migration test to read it in and verify its contents after migration.
  // prv_save_known_settings_file("activity_settings.v1");

  // Load the v1 settings format.
  prv_load_settings_file_onto_pfs("activity_settings.v1", ACTIVITY_SETTINGS_FILE_NAME);

  // Make sure it got migrated correctly.
  prv_activity_init_and_set_enabled(true);
  prv_assert_known_settings();
}

// ---------------------------------------------------------------------------------------
// Test that we correctly migrate version 2 settings files, where metric values were stored
// as uint16_t
PBL_TEST(activity, migrate_settings_v2) {
  // Layout of an ActivitySettingsValueHistory record in settings file versions <= 2
  typedef struct {
    uint32_t utc_sec;
    uint16_t values[ACTIVITY_HISTORY_DAYS];
  } ActivitySettingsValueHistoryV2;

  // Build a version 2 settings file by hand
  pbl_fs_unlink(ACTIVITY_SETTINGS_FILE_NAME);
  struct pbl_settings_file file;
  pbl_test_assert_eq(
      pbl_settings_open(&file, ACTIVITY_SETTINGS_FILE_NAME, ACTIVITY_SETTINGS_FILE_LEN), 0);

  ActivitySettingsKey key = ActivitySettingsKeyVersion;
  const uint16_t version = 2;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), &version, sizeof(version)), 0);

  const ActivitySettingsValueHistoryV2 step_history = {
    .utc_sec = pbl_realtime(),
    .values = {60000, 65535, 300, 200, 100},
  };
  key = ActivitySettingsKeyStepCountHistory;
  pbl_test_assert_eq(
      pbl_settings_set(&file, &key, sizeof(key), &step_history, sizeof(step_history)), 0);

  const uint16_t last_vmc = 1234;
  key = ActivitySettingsKeyLastVMC;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), &last_vmc, sizeof(last_vmc)), 0);

  // Stored sessions are not metric records; the migration must copy them verbatim
  typedef struct PBL_PACKED {
    uint32_t start_utc;
    uint16_t length_min;
    uint8_t type;
    uint8_t flags;
    ActivitySessionDataStepping step_data;
  } ActivitySessionV1;
  ActivitySessionV1 sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT] = {};
  sessions[0] = (ActivitySessionV1){
    .start_utc = pbl_realtime() - PBL_SEC_PER_HOUR,
    .length_min = 42,
    .type = ActivitySessionType_Walk,
    .step_data = {
      .steps = 4200,
      .active_kcalories = 120,
      .resting_kcalories = 80,
      .distance_meters = 3000,
    },
  };
  key = ActivitySettingsKeyStoredActivities;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), sessions, sizeof(sessions)), 0);

  pbl_settings_close(&file);

  // Initializing triggers the migration
  prv_activity_init_and_set_enabled(true);

  // History values must survive the migration, widened to uint32_t
  ASSERT_EQUAL_METRIC_HISTORY(
      ActivityMetricStepCount,
      ((const uint32_t[ACTIVITY_HISTORY_DAYS]){60000, 65535, 300, 200, 100}));

  // Scalar metric records must survive too
  int32_t vmc;
  pbl_test_assert(activity_get_metric(ActivityMetricLastVMC, 1, &vmc));
  pbl_test_assert_eq(vmc, 1234);

  // Stored sessions must come through the migration unchanged
  uint32_t session_entries = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
  ActivitySession loaded_sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
  pbl_test_assert(activity_get_sessions(&session_entries, loaded_sessions));
  pbl_test_assert_eq(session_entries, 1);
  pbl_test_assert_eq(loaded_sessions[0].start_utc, sessions[0].start_utc);
  pbl_test_assert_eq(loaded_sessions[0].length_min, 42);
  pbl_test_assert_eq(loaded_sessions[0].type, ActivitySessionType_Walk);
  pbl_test_assert_eq(loaded_sessions[0].step_data.steps, 4200);
  pbl_test_assert_eq(loaded_sessions[0].step_data.distance_meters, 3000);
}

PBL_TEST(activity, load_unknown_session_type) {
  typedef struct PBL_PACKED {
    uint32_t start_utc;
    uint16_t length_min;
    uint8_t type;
    uint8_t flags;
    ActivitySessionDataStepping step_data;
  } ActivitySessionV1;

  pbl_fs_unlink(ACTIVITY_SETTINGS_FILE_NAME);
  struct pbl_settings_file file;
  pbl_test_assert_eq(
      pbl_settings_open(&file, ACTIVITY_SETTINGS_FILE_NAME, ACTIVITY_SETTINGS_FILE_LEN), 0);
  ActivitySettingsKey key = ActivitySettingsKeyVersion;
  const uint16_t version = ACTIVITY_SETTINGS_CURRENT_VERSION;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), &version, sizeof(version)), 0);

  // A later firmware stored a session of a type this one doesn't have, between two it does
  const uint32_t now = pbl_realtime();
  ActivitySessionV1 sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT] = {};
  sessions[0] = (ActivitySessionV1){
    .start_utc = now - 60 * PBL_SEC_PER_MIN,
    .length_min = 15,
    .type = ActivitySessionType_Walk,
    .step_data = {.steps = 3000},
  };
  sessions[1] = (ActivitySessionV1){
    .start_utc = now - 40 * PBL_SEC_PER_MIN,
    .length_min = 15,
    .type = ActivitySessionTypeCount,
    .step_data = {.steps = 100},
  };
  sessions[2] = (ActivitySessionV1){
    .start_utc = now - 20 * PBL_SEC_PER_MIN,
    .length_min = 15,
    .type = ActivitySessionType_Run,
    .step_data = {.steps = 5000},
  };
  key = ActivitySettingsKeyStoredActivities;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), sessions, sizeof(sessions)), 0);
  pbl_settings_close(&file);

  // It is left out, the others are kept
  prv_activity_init_and_set_enabled(true);
  uint32_t session_entries = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
  ActivitySession loaded_sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
  pbl_test_assert(activity_get_sessions(&session_entries, loaded_sessions));
  pbl_test_assert_eq(session_entries, 2);
  pbl_test_assert_eq(loaded_sessions[0].type, ActivitySessionType_Walk);
  pbl_test_assert_eq(loaded_sessions[0].step_data.steps, 3000);
  pbl_test_assert_eq(loaded_sessions[1].type, ActivitySessionType_Run);
  pbl_test_assert_eq(loaded_sessions[1].step_data.steps, 5000);
}

PBL_TEST(activity, load_32_bit_times) {
  // Layout of a stored session, as earlier firmware reads it
  typedef struct PBL_PACKED {
    uint32_t start_utc;
    uint16_t length_min;
    uint8_t type;
    uint8_t flags;
    ActivitySessionDataStepping step_data;
  } ActivitySessionV1;

  // Layout of a history record as earlier firmware reads it
  typedef struct {
    uint32_t utc_sec;
    uint32_t values[ACTIVITY_HISTORY_DAYS];
  } ActivitySettingsValueHistoryV3;

  // Build a version 3 settings file the way earlier firmware wrote it
  pbl_fs_unlink(ACTIVITY_SETTINGS_FILE_NAME);
  struct pbl_settings_file file;
  pbl_test_assert_eq(
      pbl_settings_open(&file, ACTIVITY_SETTINGS_FILE_NAME, ACTIVITY_SETTINGS_FILE_LEN), 0);
  ActivitySettingsKey key = ActivitySettingsKeyVersion;
  const uint16_t version = 3;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), &version, sizeof(version)), 0);
  key = ActivitySettingsKeyStepCountHistory;
  const ActivitySettingsValueHistoryV3 history = {
    .utc_sec = pbl_realtime(),
    .values = {70000, 300, 200, 100},
  };
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), &history, sizeof(history)), 0);

  ActivitySessionV1 sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT] = {};
  _Static_assert(sizeof(sessions) == 512, "stored sessions record size");
  sessions[0] = (ActivitySessionV1){
    .start_utc = pbl_realtime() - PBL_SEC_PER_HOUR,
    .length_min = 42,
    .type = ActivitySessionType_Walk,
    .step_data = {.steps = 4200, .distance_meters = 3000},
  };
  key = ActivitySettingsKeyStoredActivities;
  pbl_test_assert_eq(pbl_settings_set(&file, &key, sizeof(key), sessions, sizeof(sessions)), 0);

  const uint32_t last_step_utc = pbl_realtime() - 2 * PBL_SEC_PER_HOUR;
  key = ActivitySettingsKeyLastStepActivityUTC;
  pbl_test_assert_eq(
      pbl_settings_set(&file, &key, sizeof(key), &last_step_utc, sizeof(last_step_utc)), 0);
  pbl_settings_close(&file);

  prv_activity_init_and_set_enabled(true);

  uint32_t session_entries = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
  ActivitySession loaded_sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
  pbl_test_assert(activity_get_sessions(&session_entries, loaded_sessions));
  pbl_test_assert_eq(session_entries, 1);
  pbl_test_assert(loaded_sessions[0].start_utc == sessions[0].start_utc);
  pbl_test_assert_eq(loaded_sessions[0].length_min, 42);
  pbl_test_assert_eq(loaded_sessions[0].type, ActivitySessionType_Walk);
  pbl_test_assert_eq(loaded_sessions[0].step_data.steps, 4200);
  pbl_test_assert_eq(loaded_sessions[0].step_data.distance_meters, 3000);

  ActivityState *state = activity_private_state();
  pbl_test_assert(state->logged_step_activity_exit_at_utc == last_step_utc);

  // Sessions are saved back in the same layout
  struct pbl_settings_file *activity_file = activity_private_settings_open();
  pbl_test_assert(activity_file);
  pbl_test_assert_eq(activity_sessions_prv_save(activity_file), 0);
  key = ActivitySettingsKeyStoredActivities;
  pbl_test_assert_eq(pbl_settings_get_len(activity_file, &key, sizeof(key)), sizeof(sessions));
  ActivitySessionV1 saved[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
  pbl_test_assert_eq(pbl_settings_get(activity_file, &key, sizeof(key), saved, sizeof(saved)), 0);
  pbl_test_assert(memcmp(saved, sessions, sizeof(saved)) == 0);
  activity_private_settings_close(activity_file);

  // And load again
  activity_stop_tracking();
  fake_sys_work_callbacks_invoke_pending();
  prv_activity_init_and_set_enabled(true);
  session_entries = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
  pbl_test_assert(activity_get_sessions(&session_entries, loaded_sessions));
  pbl_test_assert_eq(session_entries, 1);
  pbl_test_assert(loaded_sessions[0].start_utc == sessions[0].start_utc);
  pbl_test_assert_eq(loaded_sessions[0].step_data.steps, 4200);

  // The history keeps the layout earlier firmware reads, in a version 3 file
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){70000, 300, 200, 100}));
  pbl_test_assert_eq(
      pbl_settings_open(&file, ACTIVITY_SETTINGS_FILE_NAME, ACTIVITY_SETTINGS_FILE_LEN), 0);
  key = ActivitySettingsKeyStepCountHistory;
  pbl_test_assert_eq(pbl_settings_get_len(&file, &key, sizeof(key)),
                     sizeof(ActivitySettingsValueHistoryV3));
  key = ActivitySettingsKeyVersion;
  uint16_t stored_version = 0;
  pbl_test_assert_eq(
      pbl_settings_get(&file, &key, sizeof(key), &stored_version, sizeof(stored_version)), 0);
  pbl_test_assert_eq(stored_version, 3);
  pbl_settings_close(&file);
}

// ----------------------------------------------------------------------------
// Health event callback used to look for sleep events generated by the health_events test
static struct health_event s_captured_sleep_event = {};
static int s_num_captured_sleep_events = 0;
static void prv_fake_sleep_event_cb(const struct health_event *event) {
  if (event->type == HealthEventSleepUpdate) {
    s_captured_sleep_event = *event;
    s_num_captured_sleep_events++;
  }
}

// ----------------------------------------------------------------------------
// Health event callback used to look for history update events generated by the health_events
// test
static struct health_event s_captured_history_event = {};
static int s_num_captured_history_events = 0;
static void prv_fake_history_event_cb(const struct health_event *event) {
  if (event->type == HealthEventSignificantUpdate) {
    s_captured_history_event = *event;
    s_num_captured_history_events++;
  }
}

// ---------------------------------------------------------------------------------------
// Test that we generate health events at the appropriate time
PBL_TEST(activity, health_events) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // -----------------------------------
  // Test that we receive step update events
  prv_reset_health_events(nullptr);
  // Feed in 100 steps/minute over 1 minute. We should get some step update events
  prv_feed_canned_accel_data(1 * PBL_SEC_PER_MIN, 100, ActivitySleepStateAwake);

  uint32_t event_count = s_num_health_events;
  // Our fake algorithm generates a step update once a second
  pbl_test_assert_eq(event_count, 1 * PBL_SEC_PER_MIN);

  struct health_event event = s_last_health_event;
  pbl_test_assert_eq(event.type, HealthEventMovementUpdate);

  // -----------------------------------
  // Test that we receive sleep update events
  prv_reset_captured_dls_data();

  // Falling asleep for 30 minutes
  prv_feed_canned_accel_data(30 * PBL_SEC_PER_MIN, 5, ActivitySleepStateAwake);

  // Starting at 10:31pm: 1 Cycle of light (60 min), deep (50 min)
  prv_reset_health_events(prv_fake_sleep_event_cb);
  s_captured_sleep_event = (struct health_event){};
  s_num_captured_sleep_events = 0;
  prv_feed_canned_accel_data(60 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);
  prv_feed_canned_accel_data(50 * PBL_SEC_PER_MIN, 0, ActivitySleepStateRestfulSleep);

  prv_feed_canned_accel_data(15 * PBL_SEC_PER_MIN, 0, ActivitySleepStateAwake);

  prv_feed_canned_accel_data(60 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);
  prv_feed_canned_accel_data(50 * PBL_SEC_PER_MIN, 0, ActivitySleepStateRestfulSleep);

  // Wait long enough for our recompute sleep logic to run.
  prv_feed_canned_accel_data(PBL_SEC_PER_MIN * ACTIVITY_SESSION_UPDATE_MIN, 60,
                             ActivitySleepStateAwake);

  // See if we got the expected sleep events
  pbl_test_assert(s_num_captured_sleep_events > 0);

  event = s_captured_sleep_event;
  pbl_test_assert_eq(event.type, HealthEventSleepUpdate);

  // -----------------------------------
  // Test that we receive history update events
  prv_reset_health_events(prv_fake_history_event_cb);
  s_captured_history_event = (struct health_event){};
  s_num_captured_history_events = 0;

  // Get the current day_id
  int32_t actual;
  activity_get_metric(ActivityMetricStepCount, 1, &actual);

  // Wait long enough for a midnight rollover. All tests start at 5pm, so if we wait
  // 7 hours, we should get a midnight rollover
  prv_feed_canned_accel_data(7 * PBL_SEC_PER_HOUR, 0, ActivitySleepStateAwake);

  // See if we got the expected history events
  pbl_test_assert_eq(s_num_captured_history_events, 1);

  event = s_captured_history_event;
  pbl_test_assert_eq(event.type, HealthEventSignificantUpdate);
  prv_reset_health_events(nullptr);
}

// ---------------------------------------------------------------------------------------
// Test derived sleep metrics after the watch goes through a timezone change.
PBL_TEST(activity, sleep_after_timezone_change) {
  int32_t value;

  // ----------------------------------------------------------------------------
  // Let's start out in EST time when tracking starts. All of our tests start at 5pm UTC, which is
  // 12pm EST. Let's start out in this time zone then switch back to PST right before we fall
  // asleep. This replicates the conditions of an old sleep tracking bug.
  TimezoneInfo tz_info = {
    .tm_zone = "EST",
    .tm_gmtoff = -5 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Advance to 6pm EST
  prv_feed_canned_accel_data(6 * PBL_SEC_PER_HOUR, 50, ActivitySleepStateAwake);

  // switch into PST (which would be 3pm)
  tz_info = (TimezoneInfo){
    .tm_zone = "PST",
    .tm_gmtoff = -8 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  // Walk some more until 11pm PST
  prv_feed_canned_accel_data(8 * PBL_SEC_PER_HOUR, 50, ActivitySleepStateAwake);

  // Starting at 11pm: 2 Cycles of 3 hrs each light (165 min), awake (15 min)
  for (int i = 0; i < 2; i++) {
    prv_feed_canned_accel_data(165 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);

    prv_feed_canned_accel_data(15 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);
  }

  activity_get_metric(ActivityMetricSleepEnterAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 23 * PBL_SEC_PER_HOUR /* 11pm */);

  activity_get_metric(ActivityMetricSleepTotalSeconds, 1, &value);
  pbl_test_assert_eq(value, 330 * PBL_SEC_PER_MIN);

  activity_get_metric(ActivityMetricSleepExitAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 4 * PBL_SEC_PER_HOUR + 45 * PBL_SEC_PER_MIN /* 4:45am */);

  // Assert that we got the same sleep sessions using the activity service as we do using
  // the health API
  prv_assert_equal_activity_and_health_sleep_sessions(2);

  // ----------------------------------------------------------------------------
  // The previous test left us at 5am PST. Let's try going the other way and switch from PST to
  // EST right before we fall asleep
  // Advance to 11pm PST
  prv_feed_canned_accel_data(18 * PBL_SEC_PER_HOUR, 50, ActivitySleepStateAwake);

  // It is now 11pm PST. Switch to EST, which would be 2am
  tz_info = (TimezoneInfo){
    .tm_zone = "EST",
    .tm_gmtoff = -5 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  // Starting at 2am EST: 2 Cycles of 3 hrs each light (165 min), awake (15 min)
  for (int i = 0; i < 2; i++) {
    prv_feed_canned_accel_data(165 * PBL_SEC_PER_MIN, 0, ActivitySleepStateLightSleep);

    prv_feed_canned_accel_data(15 * PBL_SEC_PER_MIN, 20, ActivitySleepStateAwake);
  }

  activity_get_metric(ActivityMetricSleepEnterAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 2 * PBL_SEC_PER_HOUR /* 2am */);

  activity_get_metric(ActivityMetricSleepTotalSeconds, 1, &value);
  pbl_test_assert_eq(value, 330 * PBL_SEC_PER_MIN);

  activity_get_metric(ActivityMetricSleepExitAtSeconds, 1, &value);
  pbl_test_assert_eq(value, 7 * PBL_SEC_PER_HOUR + 45 * PBL_SEC_PER_MIN /* 7:45am */);

  // Assert that we got the same sleep sessions using the activity service as we do using
  // the health API
  prv_assert_equal_activity_and_health_sleep_sessions(2);
}

// ---------------------------------------------------------------------------------------
// Test that the health service correctly interpolates when asked for a metric over partial days
PBL_TEST(activity, health_service_interpolation) {
  // Let's start out in PST time when tracking starts. All of our tests start at 5pm UTC, which is
  // 9am PST.
  TimezoneInfo tz_info = {
    .tm_zone = "PST",
    .tm_gmtoff = -8 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Feed in 100 steps/min over 10 minutes, for a total of 1000 steps for today
  prv_feed_canned_accel_data(10 * PBL_SEC_PER_MIN, 100, ActivitySleepStateAwake);

  // Wait long enough until we start the next day (15 hours)
  prv_feed_canned_accel_data(PBL_SEC_PER_HOUR * 15, 0, ActivitySleepStateAwake);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){0, 1000, 0, 0, 0, 0, 0}));

  // Feed in 100 steps/min over 20 minutes, for a total of 2000 steps for today
  prv_feed_canned_accel_data(20 * PBL_SEC_PER_MIN, 100, ActivitySleepStateAwake);

  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){2000, 1000, 0, 0, 0, 0, 0}));

  // If we ask for the sum of the latter half of yesterday, we should get 500
  HealthValue steps =
      health_service_sum(HealthMetricStepCount, time_start_of_today() - (12 * PBL_SEC_PER_HOUR),
                         time_start_of_today());
  pbl_test_assert_eq(steps, 500);

  // If we ask for the sum from latter half of yesterday till now, we should get 2500
  steps = health_service_sum(HealthMetricStepCount, time_start_of_today() - (12 * PBL_SEC_PER_HOUR),
                             pbl_realtime());
  pbl_test_assert_eq(steps, 2500);

  // If we ask for the sum from latter half of yesterday till half of today, we should get 1500
  time_t elapsed_today = pbl_realtime() - time_start_of_today();
  steps = health_service_sum(HealthMetricStepCount, time_start_of_today() - (12 * PBL_SEC_PER_HOUR),
                             time_start_of_today() + (elapsed_today / 2));
  pbl_test_assert_eq(steps, 1500);
}

// ---------------------------------------------------------------------------------------
// Test distance using various speeds and user dimensions
typedef struct {
  int height_in;
  int gender;
  int steps;
  float seconds;
  int exp_distance_m; // expected distance
} DistanceTestParams;

PBL_TEST(activity, distance) {
  int32_t value;

  // The health_service calls expect to be in the app or worker task
  stub_pebble_tasks_set_current(PebbleTask_App);

  DistanceTestParams tests[] = {
    {69, ActivityGenderMale, 19177, 6360, 23352}, {69, ActivityGenderMale, 10351, 3600, 11764},
    {69, ActivityGenderMale, 3003, 1560, 2398},   {69, ActivityGenderMale, 3423, 2100, 2881},
    {65, ActivityGenderFemale, 6940, 3120, 8047}, {65, ActivityGenderFemale, 4577, 2460, 3508},
    {63, ActivityGenderFemale, 4738, 1860, 4989}, {63, ActivityGenderFemale, 4799, 1860, 5134},
    {63, ActivityGenderFemale, 2896, 1500, 2334}, {71, ActivityGenderMale, 7529, 4020, 5568},
    {67, ActivityGenderMale, 6592, 3960, 6067},   {73, ActivityGenderMale, 4467, 1740, 5118},
    {73, ActivityGenderMale, 4080, 1800, 5102},   {73, ActivityGenderMale, 2890, 1680, 2382},
    {73, ActivityGenderMale, 4143, 2400, 3251},   {64, ActivityGenderMale, 4373, 1823, 4168},
    {64, ActivityGenderMale, 642, 384, 483},      {64, ActivityGenderMale, 4455, 1819, 4072},
    {64, ActivityGenderMale, 2008, 1229, 1448},   {64, ActivityGenderMale, 2217, 1302, 1674},
    {64, ActivityGenderMale, 4568, 1820, 4152},
  };

  // Init the time
  struct pbl_tm time_tm = s_init_time_tm;
  time_tm.tm_mday += 1;
  time_t utc_sec = pbl_mktime(&time_tm);
  pbl_realtime_set(utc_sec);
  fake_sys_work_callbacks_invoke_pending();

  int act_distance[PBL_ARRAY_SIZE(tests)];
  const int k_elapsed_sec = 2 * PBL_SEC_PER_MIN;

  // Evaluate each test case
  for (int i = 0; i < PBL_ARRAY_SIZE(tests); i++) {
    DistanceTestParams *params = &tests[i];

    // Advance to new day to reset the distance
    utc_sec += PBL_SEC_PER_DAY;
    pbl_realtime_set(utc_sec);
    prv_activity_init_and_set_enabled(true);

    // Set the user's dimensions
    activity_prefs_set_height_mm((int)(params->height_in * 25.4));
    activity_prefs_set_gender(params->gender);

    // Start activity tracking. This method assumes it can be called from any task, so we must
    // invoke system callbacks to handle its SysWorkq callback.
    activity_start_tracking(false /*test_mode*/);
    fake_sys_work_callbacks_invoke_pending();

    // Feed in the test cadence for 2 minutes. Compute the expected distance in 2 minutes
    // as well
    int steps_per_minute = (int)((float)params->steps / params->seconds * PBL_SEC_PER_MIN);
    int exp_distance_m =
        PBL_DIV_ROUND_CLOSEST(params->exp_distance_m * k_elapsed_sec, params->seconds);

    // Feed in the test cadence for the given amount of time
    prv_feed_canned_accel_data(k_elapsed_sec, steps_per_minute, ActivitySleepStateAwake);

    activity_get_metric(ActivityMetricStepCount, 1, &value);
    pbl_test_assert_near(
        value, PBL_DIV_ROUND_CLOSEST(steps_per_minute * k_elapsed_sec, PBL_SEC_PER_MIN), 5);

    activity_get_metric(ActivityMetricDistanceMeters, 1, &value);
    act_distance[i] = value;
    float err = abs(exp_distance_m - value);
    float pct_err = err * 100.0 / exp_distance_m;
    printf(
        "\nTest %d: height:%d, steps:%d, seconds:%.1f, exp_distance:%d, exp_distance_2min:%d, "
        "act_distance_2min:%" PRIu32 ", pct_err: %.2f%% \n",
        i, params->height_in, params->steps, params->seconds, params->exp_distance_m,
        exp_distance_m, value, pct_err);

    // Check the percent error
    pbl_test_assert(pct_err < 25);
    pbl_test_assert_eq(value, health_service_sum_today(HealthMetricWalkedDistanceMeters));

    activity_stop_tracking();
    fake_sys_work_callbacks_invoke_pending();
  }

  // Print summary of results
  printf("\ntest  height  steps  seconds  cadence  exp_dist  exp_dist_2min  act_dist_2min   %%err");
  printf("\n------------------------------------------------------------------------------------");
  float pct_err_sum = 0;
  for (int i = 0; i < PBL_ARRAY_SIZE(tests); i++) {
    DistanceTestParams *params = &tests[i];

    int steps_per_minute = (int)((float)params->steps / params->seconds * PBL_SEC_PER_MIN);
    int exp_distance_m =
        PBL_DIV_ROUND_CLOSEST(params->exp_distance_m * k_elapsed_sec, params->seconds);
    float err = act_distance[i] - exp_distance_m;
    float pct_err = err * 100.0 / exp_distance_m;
    printf("\n%4d  %5d   %4d   %7.2f  %7d   %7d  %13d  %13d    %+.2f", i, params->height_in,
           params->steps, params->seconds, steps_per_minute, params->exp_distance_m, exp_distance_m,
           act_distance[i], pct_err);
    pct_err_sum += pct_err >= 0 ? pct_err : -pct_err;
  }

  printf("\n--------------------------");
  float avg_pct_err = pct_err_sum / PBL_ARRAY_SIZE(tests);
  printf("\nAVERAGE PCT ERROR: %.2f", avg_pct_err);

  // Check the overall percent error
  pbl_test_assert(avg_pct_err < 10);
}

// --------------------------------------------------------------------------------------------
// Advance through time simulating the heart rate manager calls
static int s_num_hrm_callbacks;
// Algorithm confidence of the simulated readings, or OFF_WRIST.
#define CONF_EXCELLENT  (95)
#define CONF_GOOD       (85)
#define CONF_ACCEPTABLE (70)
#define CONF_WORST      (20)
#define OFF_WRIST       (-1)
static void prv_advance_time_hr(uint32_t num_sec, uint8_t bpm, int confidence,
                                bool force_continuous) {
  // Call the minute handler, which computes the minute stats and saves them to data logging
  // as well as the sleep PFS file.
  for (int i = 0; i < num_sec; i++) {
    fake_rtc_set_ticks(pbl_uptime_ticks() + PBL_TICK_HZ);
    pbl_realtime_set(pbl_realtime() + 1);

    if ((s_hrm_manager_update_interval == 1) || force_continuous) {
      PebbleHRMEvent hrm_event = {
        .event_type = HRMEvent_BPM,
        .bpm.bpm = bpm,
        .bpm.confidence = (confidence == OFF_WRIST) ? 0 : confidence,
        .bpm.off_wrist = (confidence == OFF_WRIST),
      };
      prv_hrm_subscription_cb(&hrm_event, nullptr);
      s_num_hrm_callbacks++;
    }
    if ((pbl_realtime() % PBL_SEC_PER_MIN) == 0) {
      prv_minute_sys_work_cb(nullptr);
    }
  }
}

// ---------------------------------------------------------------------------------------
// Test that we subscribe to the HR events at the expected times
PBL_TEST(activity, hrm_sampling_period) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();
  s_test_alg_state.orientation = 0x11; // Not flat

  prv_advance_time_hr((10 * PBL_SEC_PER_MIN), 100 /*bpm*/, CONF_GOOD, false /*force_continuous*/);

  // Should be 1 second sampling when we start up
  pbl_test_assert_eq(s_hrm_manager_update_interval, 1);

  // The last update time should be 0
  int32_t last_update_utc;
  activity_get_metric(ActivityMetricHeartRateRawUpdatedTimeUTC, 1, &last_update_utc);
  pbl_test_assert_eq(last_update_utc, 0);

  // Simulate callbacks one second away from turning down the sampling rate
  // Use Acceptable (low confidence) because of the short circuiting in
  // `prv_heart_rate_subscription_update`
  prv_advance_time_hr(ACTIVITY_DEFAULT_HR_ON_TIME_SEC - 1, 100 /*bpm*/, CONF_ACCEPTABLE,
                      false /*force_continuous*/);

  // The last update time should be within a second
  activity_get_metric(ActivityMetricHeartRateRawUpdatedTimeUTC, 1, &last_update_utc);
  pbl_test_assert(last_update_utc >= pbl_realtime() - 1);
  pbl_test_assert(last_update_utc <= pbl_realtime());

  // Should still be sampling every 1 second
  pbl_test_assert_eq(s_hrm_manager_update_interval, 1);

  // Tick one more second, should trigger slow sampling
  prv_advance_time_hr(1, 100 /*bpm*/, CONF_GOOD, false /*force_continuous*/);
  // Should be back to no sampling by now (very large sampling period)
  pbl_test_assert(s_hrm_manager_update_interval > PBL_SEC_PER_HOUR);

  // A flat watch that the HRM last saw on the wrist (e.g. a wrist resting on a desk) must still
  // be sampled.
  s_test_alg_state.orientation = 0x00; // Flat
  for (uint32_t i = 0; i < (10 * PBL_SEC_PER_MIN); i++) {
    prv_advance_time_hr(1, 100 /*bpm*/, CONF_ACCEPTABLE, false /*force_continuous*/);
    if (s_hrm_manager_update_interval == 1) {
      break;
    }
  }
  pbl_test_assert_eq(s_hrm_manager_update_interval, 1);

  // Finish that window with off-wrist readings, so the HRM now reports the watch off the wrist.
  for (uint32_t i = 0; i < ACTIVITY_DEFAULT_HR_ON_TIME_SEC; i++) {
    prv_advance_time_hr(1, 0 /*bpm*/, OFF_WRIST, false /*force_continuous*/);
    if (s_hrm_manager_update_interval != 1) {
      break;
    }
  }
  pbl_test_assert(s_hrm_manager_update_interval > PBL_SEC_PER_HOUR);

  // Flat and off-wrist: the next sampling period must not start a measurement.
  prv_advance_time_hr((10 * PBL_SEC_PER_MIN), 100 /*bpm*/, CONF_GOOD, false /*force_continuous*/);
  pbl_test_assert(s_hrm_manager_update_interval > PBL_SEC_PER_HOUR);

  // Advance to our next sampling period, the watch is no longer flat so we should be sampling.
  // The period has already expired during the flat advance above, so just advance until
  // the next minute boundary triggers the subscription update and starts sampling.
  s_test_alg_state.orientation = 0x22; // Not flat
  for (uint32_t i = 0; i < (10 * PBL_SEC_PER_MIN); i++) {
    prv_advance_time_hr(1, 100 /*bpm*/, CONF_GOOD, false /*force_continuous*/);
    if (s_hrm_manager_update_interval == 1) {
      break;
    }
  }
  pbl_test_assert_eq(s_hrm_manager_update_interval, 1);
}

// ---------------------------------------------------------------------------------------
// Test that average heart rate is reported correctly
PBL_TEST(activity, hrm_median) {
  int32_t median, total_weight;

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // Reset the median
  activity_metrics_prv_reset_hr_stats();

  // Our previous median should be since we have no data
  int32_t last_median;
  int32_t last_update_utc;
  activity_get_metric(ActivityMetricHeartRateFilteredBPM, 1, &last_median);
  activity_get_metric(ActivityMetricHeartRateFilteredUpdatedTimeUTC, 1, &last_update_utc);
  pbl_test_assert_eq(last_median, 0);
  pbl_test_assert_eq(last_update_utc, 0);

  // Simulate some HRM callbacks with no heart rate, should get 0 median
  prv_advance_time_hr(10 /*sec*/, 0 /*hr*/, CONF_GOOD, true /*force_continuous*/);
  activity_metrics_prv_get_median_hr_bpm(&median, &total_weight);
  pbl_test_assert_eq(median, 0);
  pbl_test_assert_eq(total_weight, 0);

  // Our previous median should be since we have no data (valid data)
  activity_get_metric(ActivityMetricHeartRateFilteredBPM, 1, &last_median);
  activity_get_metric(ActivityMetricHeartRateFilteredUpdatedTimeUTC, 1, &last_update_utc);
  pbl_test_assert_eq(last_median, 0);
  pbl_test_assert_eq(last_update_utc, 0);

  // Simulate some HRM callbacks with non-zero heart rate
  prv_advance_time_hr(3 /*sec*/, 50 /*hr*/, CONF_GOOD, true /*force_continuous*/);
  prv_advance_time_hr(3 /*sec*/, 100 /*hr*/, CONF_GOOD, true /*force_continuous*/);
  prv_advance_time_hr(1 /*sec*/, 51 /*hr*/, CONF_GOOD, true /*force_continuous*/);
  prv_advance_time_hr(8 /*sec*/, 120 /*hr*/, CONF_WORST, true /*force_continuous*/);
  prv_minute_sys_work_cb(nullptr);
  activity_metrics_prv_get_median_hr_bpm(&median, &total_weight);
  pbl_test_assert_eq(median, 51);

  // The last median should be stored and accessible via the LastStableBPM metric
  activity_get_metric(ActivityMetricHeartRateFilteredBPM, 1, &last_median);
  activity_get_metric(ActivityMetricHeartRateFilteredUpdatedTimeUTC, 1, &last_update_utc);
  pbl_test_assert_eq(last_median, 51);
  pbl_test_assert(last_update_utc >= pbl_realtime() - 1);
  pbl_test_assert(last_update_utc <= pbl_realtime());

  // Reset the stats, the median should be 0
  activity_metrics_prv_reset_hr_stats();
  activity_metrics_prv_get_median_hr_bpm(&median, &total_weight);
  pbl_test_assert_eq(median, 0);

  // But the last stable BPM shouldn't get wiped
  activity_get_metric(ActivityMetricHeartRateFilteredBPM, 1, &last_median);
  activity_get_metric(ActivityMetricHeartRateFilteredUpdatedTimeUTC, 1, &last_update_utc);
  pbl_test_assert_eq(last_median, 51);
  pbl_test_assert(last_update_utc >= pbl_realtime() - 1);
  pbl_test_assert(last_update_utc <= pbl_realtime());
}

static uint32_t s_num_hr_events;
static struct health_event s_last_hr_event;
static void prv_fake_hr_event_handler(const struct health_event *e) {
  s_num_hr_events++;
  s_last_hr_event = *e;
}

// ---------------------------------------------------------------------------------------
// Test that some HRM events aren't passed on from activity service
PBL_TEST(activity, hrm_ignore) {
  s_num_hr_events = 0;

  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  prv_reset_health_events(prv_fake_hr_event_handler);

  // Should not fire off an event. Bad HR reading
  prv_advance_time_hr(1 /*sec*/, 0 /*hr*/, CONF_GOOD, true /*force_continuous*/);
  pbl_test_assert_eq(s_num_hr_events, 0);

  // Should fire off an event. Good HR and Good quality
  prv_advance_time_hr(1 /*sec*/, 120 /*hr*/, CONF_GOOD, true /*force_continuous*/);
  pbl_test_assert_eq(s_num_hr_events, 1);

  // Should fire off an event. OffWrist, tell clients
  prv_advance_time_hr(1 /*sec*/, 120 /*hr*/, OFF_WRIST, true /*force_continuous*/);
  int32_t raw_bpm;
  int32_t raw_confidence;
  pbl_test_assert_eq(s_num_hr_events, 2);
  pbl_test_assert_eq(s_last_hr_event.data.heart_rate_update.current_bpm, 0);
  pbl_test_assert(s_last_hr_event.data.heart_rate_update.off_wrist);
  activity_get_metric(ActivityMetricHeartRateRawBPM, 1, &raw_bpm);
  activity_get_metric(ActivityMetricHeartRateRawConfidence, 1, &raw_confidence);
  pbl_test_assert_eq(raw_bpm, 0);
  pbl_test_assert_eq(raw_confidence, 0);

  // Should fire off an event. OffWrist, tell clients
  prv_advance_time_hr(1 /*sec*/, 0 /*hr*/, OFF_WRIST, true /*force_continuous*/);
  pbl_test_assert_eq(s_num_hr_events, 3);
  pbl_test_assert_eq(s_last_hr_event.data.heart_rate_update.current_bpm, 0);
  pbl_test_assert(s_last_hr_event.data.heart_rate_update.off_wrist);
  activity_get_metric(ActivityMetricHeartRateRawBPM, 1, &raw_bpm);
  activity_get_metric(ActivityMetricHeartRateRawConfidence, 1, &raw_confidence);
  pbl_test_assert_eq(raw_bpm, 0);
  pbl_test_assert_eq(raw_confidence, 0);

  // Should fire off an event. Good HR and Good Quality
  prv_advance_time_hr(1 /*sec*/, 120 /*hr*/, CONF_EXCELLENT, true /*force_continuous*/);
  pbl_test_assert_eq(s_num_hr_events, 4);
  pbl_test_assert_eq(s_last_hr_event.data.heart_rate_update.current_bpm, 120);
  pbl_test_assert(!s_last_hr_event.data.heart_rate_update.off_wrist);
  pbl_test_assert_eq(s_last_hr_event.data.heart_rate_update.confidence, CONF_EXCELLENT);
  activity_get_metric(ActivityMetricHeartRateRawBPM, 1, &raw_bpm);
  activity_get_metric(ActivityMetricHeartRateRawConfidence, 1, &raw_confidence);
  pbl_test_assert_eq(raw_bpm, 120);
  pbl_test_assert_eq(raw_confidence, CONF_EXCELLENT);

  // Should not fire off an event. Bad HR reading
  prv_advance_time_hr(1 /*sec*/, 20 /*hr*/, CONF_EXCELLENT, true /*force_continuous*/);
  pbl_test_assert_eq(s_num_hr_events, 4);
}

// ---------------------------------------------------------------------------------------
static void prv_put_spo2(uint8_t percent, uint8_t confidence, bool invalid) {
  PebbleHRMEvent hrm_event = {
    .event_type = HRMEvent_SpO2,
    .spo2 = {
      .percent = percent,
      .confidence = confidence,
      .invalid = invalid,
    },
  };
  prv_spo2_subscription_cb(&hrm_event, nullptr);
}

static uint8_t prv_take_spo2_percent(void) {
  uint8_t percent, quality;
  activity_metrics_prv_get_spo2_sample(&percent, &quality);
  return percent;
}

// Without a high-confidence reading the latest valid one is kept; once one came in, lower ones
// no longer replace it.
PBL_TEST(activity, spo2_prefers_high_confidence) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();
  ActivitySpO2Support *spo2 = &activity_private_state()->spo2;
  spo2->num_valid_samples = 0;
  spo2->num_high_confidence_samples = 0;

  prv_put_spo2(95, 60, false);
  pbl_test_assert_eq(prv_take_spo2_percent(), 95);

  prv_put_spo2(96, 70, false);
  prv_put_spo2(97, HRM_CONFIDENCE_HIGH, false);
  prv_put_spo2(94, 60, false);
  prv_put_spo2(98, 90, true /*invalid*/);
  pbl_test_assert_eq(prv_take_spo2_percent(), 97);

  prv_put_spo2(93, 60, false);
  pbl_test_assert_eq(prv_take_spo2_percent(), 0);

  prv_put_spo2(99, 90, false);
  pbl_test_assert_eq(prv_take_spo2_percent(), 99);

  pbl_test_assert_eq(spo2->num_valid_samples, 6);
  pbl_test_assert_eq(spo2->num_high_confidence_samples, 2);
}

// ---------------------------------------------------------------------------------------
// The background SpO2 window waits for a minute without walking.
PBL_TEST(activity, spo2_deferred_while_walking) {
  activity_prefs_set_spo2_enabled(true);
  activity_prefs_set_spo2_measurement_interval(HRMonitoringInterval_10Min);
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  ActivityState *state = activity_private_state();
  state->hr.currently_sampling = false;
  state->last_orientation = 0x11; // Not flat
  state->spo2.currently_sampling = false;
  state->spo2.toggled_sampling_at_ts = time_get_uptime_seconds();
  fake_rtc_set_ticks(pbl_uptime_ticks() + (11 * PBL_SEC_PER_MIN * PBL_TICK_HZ));

  s_hrm_manager_last_features = 0;
  state->last_minute_steps = ACTIVITY_SPO2_MAX_STEPS_PER_MIN + 1;
  prv_put_spo2(0, 0, true /*invalid*/);
  pbl_test_assert(!state->spo2.currently_sampling);

  state->last_minute_steps = ACTIVITY_SPO2_MAX_STEPS_PER_MIN;
  prv_put_spo2(0, 0, true /*invalid*/);
  pbl_test_assert(state->spo2.currently_sampling);
  pbl_test_assert_eq(s_hrm_manager_last_features, HRMFeature_SpO2);

  activity_prefs_set_spo2_enabled(false);
}

// ---------------------------------------------------------------------------------------
// Today is Thursday
PBL_TEST(activity, prv_set_metric) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  int32_t metric_values[ACTIVITY_HISTORY_DAYS] = {};

  // Set today's value
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_THURSDAY, 1111);

  // Set yesterday's value
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_WEDNESDAY, 2222);

  // Set last friday value
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_FRIDAY, 3333);
  activity_get_metric(ActivityMetricStepCount, 7, metric_values);
  pbl_test_assert_eq(metric_values[0], 1111);
  pbl_test_assert_eq(metric_values[1], 2222);
  pbl_test_assert_eq(metric_values[2], 0000);
  pbl_test_assert_eq(metric_values[3], 0000);
  pbl_test_assert_eq(metric_values[4], 0000);
  pbl_test_assert_eq(metric_values[5], 0000);
  pbl_test_assert_eq(metric_values[6], 3333);

  // Set the current value to something larger
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_THURSDAY, 4444);
  activity_get_metric(ActivityMetricStepCount, 1, metric_values);
  pbl_test_assert_eq(metric_values[0], 4444);

  // Set the current value to something smaller (will be ignored)
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_THURSDAY, 1);
  activity_get_metric(ActivityMetricStepCount, 1, metric_values);
  pbl_test_assert_eq(metric_values[0], 4444);

  // Values above UINT16_MAX must not wrap, for today or for history days (FIRM-3071)
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_THURSDAY, 79396);
  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_WEDNESDAY, 70000);
  activity_get_metric(ActivityMetricStepCount, 2, metric_values);
  pbl_test_assert_eq(metric_values[0], 79396);
  pbl_test_assert_eq(metric_values[1], 70000);

  // Verify some other metrics work
  activity_metrics_prv_set_metric(ActivityMetricActiveSeconds, PBL_THURSDAY, 60);
  activity_get_metric(ActivityMetricActiveSeconds, 1, metric_values);
  pbl_test_assert_eq(metric_values[0], 60);

  activity_metrics_prv_set_metric(ActivityMetricDistanceMeters, PBL_THURSDAY, 66);
  activity_metrics_prv_set_metric(ActivityMetricDistanceMeters, PBL_WEDNESDAY, 22);
  activity_get_metric(ActivityMetricDistanceMeters, 2, metric_values);
  pbl_test_assert_eq(metric_values[0], 66);
  pbl_test_assert_eq(metric_values[1], 22);
  pbl_test_assert_eq(activity_metrics_prv_get_distance_mm(), 66 * PBL_MM_PER_M);

  activity_metrics_prv_set_metric(ActivityMetricActiveKCalories, PBL_THURSDAY, 22);
  activity_metrics_prv_set_metric(ActivityMetricActiveKCalories, PBL_WEDNESDAY, 33);
  activity_get_metric(ActivityMetricActiveKCalories, 2, metric_values);
  pbl_test_assert_eq(metric_values[0], 22);
  pbl_test_assert_eq(metric_values[1], 33);
  pbl_test_assert_eq(activity_metrics_prv_get_active_calories(), 22 * ACTIVITY_CALORIES_PER_KCAL);

  activity_metrics_prv_set_metric(ActivityMetricRestingKCalories, PBL_THURSDAY, 2000);
  activity_metrics_prv_set_metric(ActivityMetricRestingKCalories, PBL_WEDNESDAY, 44);
  activity_get_metric(ActivityMetricRestingKCalories, 2, metric_values);
  pbl_test_assert_eq(metric_values[0], 2000);
  pbl_test_assert_eq(metric_values[1], 44);
  pbl_test_assert_eq(activity_metrics_prv_get_resting_calories(),
                     2000 * ACTIVITY_CALORIES_PER_KCAL);

  activity_metrics_prv_set_metric(ActivityMetricSleepTotalSeconds, PBL_THURSDAY, 60);
  activity_get_metric(ActivityMetricSleepTotalSeconds, 1, metric_values);
  pbl_test_assert_eq(metric_values[0], 60);

  activity_metrics_prv_set_metric(ActivityMetricSleepRestfulSeconds, PBL_WEDNESDAY, 60);
  activity_get_metric(ActivityMetricSleepRestfulSeconds, 2, metric_values);
  pbl_test_assert_eq(metric_values[1], 60);

  activity_metrics_prv_set_metric(ActivityMetricSleepEnterAtSeconds, PBL_THURSDAY, 60);
  activity_get_metric(ActivityMetricSleepEnterAtSeconds, 1, metric_values);
  pbl_test_assert_eq(metric_values[0], 60);

  activity_metrics_prv_set_metric(ActivityMetricSleepExitAtSeconds, PBL_WEDNESDAY, 60);
  activity_get_metric(ActivityMetricSleepExitAtSeconds, 2, metric_values);
  pbl_test_assert_eq(metric_values[1], 60);

  activity_stop_tracking();
  fake_sys_work_callbacks_invoke_pending();

  activity_metrics_prv_set_metric(ActivityMetricStepCount, PBL_THURSDAY, 5555);
  activity_get_metric(ActivityMetricStepCount, 1, metric_values);
  pbl_test_assert_eq(metric_values[0], 79396);
}

// Test that we report the that a run session is ongoing.
PBL_TEST(activity, activity_sessions_run_ongoing_then_end) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // No sessions active, ensure that asking if a run is ongoing returns false
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Run));
  pbl_test_assert_eq(0, health_service_peek_current_activities());

  // Start on known boundary
  struct pbl_tm start_tm = {
    // Jan 1, 2015, 5am
    .tm_hour = 5,
    .tm_mday = 1,
    .tm_mon = 0,
    .tm_year = 115
  };
  time_t utc_sec = pbl_mktime(&start_tm);
  pbl_realtime_set(utc_sec);

  // Add a run session
  const time_t time_elapsed = (20 * PBL_SEC_PER_MIN);
  ActivitySession run_activity = {
    .start_utc = utc_sec - time_elapsed,
    .length_min = time_elapsed,
    .type = ActivitySessionType_Run,
    .ongoing = true,
  };
  activity_sessions_prv_add_activity_session(&run_activity);

  // Run session active, ensure that asking if a run is ongoing returns true
  pbl_test_assert(activity_sessions_is_session_type_ongoing(ActivitySessionType_Run));
  pbl_test_assert_eq(HealthActivityRun, health_service_peek_current_activities());

  // Finish the run session
  utc_sec += (10 * PBL_SEC_PER_MIN);
  pbl_realtime_set(utc_sec);
  run_activity.ongoing = false;

  // Update session
  activity_sessions_prv_add_activity_session(&run_activity);

  // Run session ended, ensure that asking if a run is ongoing returns false
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Run));
  pbl_test_assert_eq(0, health_service_peek_current_activities());
}

// ---------------------------------------------------------------------------------------
// Test that we report the that a Sleep session is ongoing.
PBL_TEST(activity, activity_sessions_sleep_ongoing_then_delete) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // No sessions active, ensure that asking if a sleep session is ongoing returns false
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Sleep));
  pbl_test_assert_eq(0, health_service_peek_current_activities());

  // Start on known boundary
  struct pbl_tm start_tm = {
    // Jan 1, 2015, 5am
    .tm_hour = 5,
    .tm_mday = 1,
    .tm_mon = 0,
    .tm_year = 115
  };
  time_t utc_sec = pbl_mktime(&start_tm);
  pbl_realtime_set(utc_sec);

  // Add a Sleep session
  const time_t time_elapsed = (120 * PBL_SEC_PER_MIN);
  ActivitySession sleep_session = {
    .start_utc = utc_sec - time_elapsed,
    .length_min = time_elapsed,
    .type = ActivitySessionType_Sleep,
    .ongoing = true,
  };
  activity_sessions_prv_add_activity_session(&sleep_session);

  // Flip the switch to say we are in light sleep.
  activity_private_state()->sleep_data.cur_state = ActivitySleepStateLightSleep;

  // Sleep session active, ensure that asking if a Sleep is ongoing returns true
  pbl_test_assert(activity_sessions_is_session_type_ongoing(ActivitySessionType_Sleep));
  pbl_test_assert_eq(HealthActivitySleep, health_service_peek_current_activities());

  // Delete session
  activity_sessions_prv_delete_activity_session(&sleep_session);

  // Flip the switch to say we are in an awake state.
  activity_private_state()->sleep_data.cur_state = ActivitySleepStateAwake;

  // Sleep session ended, ensure that asking if a Sleep is ongoing returns false
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Sleep));
  pbl_test_assert_eq(0, health_service_peek_current_activities());
}

// ---------------------------------------------------------------------------------------
// Test that we report the that multiple sessions are ongoing.
PBL_TEST(activity, activity_sessions_ongoing_multiple) {
  // Start activity tracking. This method assumes it can be called from any task, so we must
  // invoke system callbacks to handle its SysWorkq callback.
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  // No sessions active, ensure that asking for run,walk,sleep returns false
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Run));
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Walk));
  pbl_test_assert(!activity_sessions_is_session_type_ongoing(ActivitySessionType_Sleep));
  pbl_test_assert_eq(0, health_service_peek_current_activities());

  // Start on known boundary
  struct pbl_tm start_tm = {
    // Jan 1, 2015, 5am
    .tm_hour = 5,
    .tm_mday = 1,
    .tm_mon = 0,
    .tm_year = 115
  };
  time_t utc_sec = pbl_mktime(&start_tm);
  pbl_realtime_set(utc_sec);

  const time_t time_elapsed = (20 * PBL_SEC_PER_MIN);

  // Add a run session
  ActivitySession run_activity = {
    .start_utc = utc_sec - time_elapsed,
    .length_min = time_elapsed,
    .type = ActivitySessionType_Run,
    .ongoing = true,
  };
  activity_sessions_prv_add_activity_session(&run_activity);

  // Add a walk session
  ActivitySession walk_activity = {
    .start_utc = utc_sec - time_elapsed,
    .length_min = time_elapsed,
    .type = ActivitySessionType_Walk,
    .ongoing = true,
  };
  activity_sessions_prv_add_activity_session(&walk_activity);

  // Add a sleep session
  ActivitySession sleep_activity = {
    .start_utc = utc_sec - time_elapsed,
    .length_min = time_elapsed,
    .type = ActivitySessionType_Sleep,
    .ongoing = true,
  };
  activity_sessions_prv_add_activity_session(&sleep_activity);

  // Flip the switch to say we are in light sleep.
  activity_private_state()->sleep_data.cur_state = ActivitySleepStateLightSleep;

  // Run,Walk,Sleep sessions active, ensure that asking if they are ongoing, it returns true
  pbl_test_assert(activity_sessions_is_session_type_ongoing(ActivitySessionType_Run));
  pbl_test_assert(activity_sessions_is_session_type_ongoing(ActivitySessionType_Walk));
  pbl_test_assert(activity_sessions_is_session_type_ongoing(ActivitySessionType_Sleep));
  pbl_test_assert_eq(HealthActivityRun | HealthActivityWalk | HealthActivitySleep,
                     health_service_peek_current_activities());
}

static void prv_set_median_hr_for_minutes(int bpm, int num_minutes) {
  const int num_samples = 15;
  activity_private_state()->hr.num_samples = num_samples;
  memset(activity_private_state()->hr.samples, bpm, num_samples);
  memset(activity_private_state()->hr.weights, 100, num_samples);

  for (int i = 0; i < num_minutes; i++) {
    prv_minute_sys_work_cb(nullptr);
  }
}

static bool prv_is_hr_elevated(void) {
  return activity_private_state()->hr.metrics.is_hr_elevated;
}

PBL_TEST(activity, update_time_in_hr_zones) {
  int32_t zone1_minutes, zone2_minutes, zone3_minutes;

  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();
  activity_metrics_prv_reset_hr_stats();

  pbl_test_assert(!prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 0);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 0);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 0);

  // Add some "regular" heart rates. This shouldn't affect our zone counts
  prv_set_median_hr_for_minutes(70 /* BPM */, 3 /* minutes */);
  pbl_test_assert(!prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 0);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 0);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 0);

  // Add some "very elevated" heart rates.
  // The zone should wait 1 minute, move up 1 zone per minute, stop at the top
  prv_set_median_hr_for_minutes(185 /* BPM */, 5 /* minutes */);
  pbl_test_assert(prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 1);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 1);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 2);

  // Add some "regular" heart rates.
  // The zone should move down 1 zone per minute
  prv_set_median_hr_for_minutes(70 /* BPM */, 4 /* minutes */);
  pbl_test_assert(!prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 2);

  // Add some more "regular" heart rates.
  // This shouldn't affect our zone counts
  prv_set_median_hr_for_minutes(70 /* BPM */, 3 /* minutes */);
  pbl_test_assert(!prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 2);

  // Add a "blip" which shouldn't affect our zone counts.
  // This shouldn't affect our zone counts
  prv_set_median_hr_for_minutes(180 /* BPM */, 1 /* minutes */);
  pbl_test_assert(prv_is_hr_elevated());
  prv_set_median_hr_for_minutes(70 /* BPM */, 1 /* minutes */);
  pbl_test_assert(!prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 2);

  // Ad some "Semi-active" heart rates
  prv_set_median_hr_for_minutes(130 /* BPM */, 3 /* minutes */);
  pbl_test_assert(prv_is_hr_elevated());
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 4);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 2);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 2);

  // Advance to a new day. The HR zone stats should get reset
  time_t utc_sec = pbl_realtime();
  utc_sec += PBL_SEC_PER_DAY;
  pbl_realtime_set(utc_sec);
  prv_minute_sys_work_cb(nullptr);
  pbl_test_assert(prv_is_hr_elevated()); // stays elevated
  activity_get_metric(ActivityMetricHeartRateZone1Minutes, 1, &zone1_minutes);
  pbl_test_assert_eq(zone1_minutes, 0);
  activity_get_metric(ActivityMetricHeartRateZone2Minutes, 1, &zone2_minutes);
  pbl_test_assert_eq(zone2_minutes, 0);
  activity_get_metric(ActivityMetricHeartRateZone3Minutes, 1, &zone3_minutes);
  pbl_test_assert_eq(zone3_minutes, 0);
}

// ---------------------------------------------------------------------------------------
// Test that we can add / delete an activity session
PBL_TEST(activity, activity_sessions_add_delete_sessions) {
  ActivitySession empty_session = {};

  ActivitySession walk_activity = {
    .start_utc = 1,
    .length_min = 5,
    .type = ActivitySessionType_Walk,
    .ongoing = true,
  };

  // Add then delete
  activity_sessions_prv_add_activity_session(&walk_activity);
  pbl_test_assert_eq(activity_private_state()->activity_sessions_count, 1);
  pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[0], &walk_activity,
                         sizeof(ActivitySession));

  activity_sessions_prv_delete_activity_session(&walk_activity);
  pbl_test_assert_eq(activity_private_state()->activity_sessions_count, 0);
  pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[0], &empty_session,
                         sizeof(ActivitySession));

  // Add lots of sessions then delete from the front
  for (int i = 0; i < ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT; i++) {
    ActivitySession activity = walk_activity;
    activity.start_utc = i;
    activity_sessions_prv_add_activity_session(&activity);
    pbl_test_assert_eq(activity_private_state()->activity_sessions_count, i + 1);
    pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[i], &activity,
                           sizeof(ActivitySession));
  }

  for (int i = 0; i < ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT; i++) {
    ActivitySession activity = walk_activity;
    activity.start_utc = i;

    ActivitySession next_activity = activity;
    next_activity.start_utc = i + 1;

    activity_sessions_prv_delete_activity_session(&activity);
    pbl_test_assert_eq(activity_private_state()->activity_sessions_count,
                       ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT - 1 - i);
    if (activity_private_state()->activity_sessions_count) {
      pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[0], &next_activity,
                             sizeof(ActivitySession));
    }
  }
  pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[0], &empty_session,
                         sizeof(ActivitySession));

  // Add lots of sessions then delete from the back
  for (int i = 0; i < ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT; i++) {
    ActivitySession activity = walk_activity;
    activity.start_utc = i;
    activity_sessions_prv_add_activity_session(&activity);
    pbl_test_assert_eq(activity_private_state()->activity_sessions_count, i + 1);
    pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[i], &activity,
                           sizeof(ActivitySession));
  }

  for (int i = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT - 1; i >= 0; i--) {
    ActivitySession activity = walk_activity;
    activity.start_utc = i;

    ActivitySession next_activity = activity;
    next_activity.start_utc = i - 1;

    activity_sessions_prv_delete_activity_session(&activity);
    pbl_test_assert_eq(activity_private_state()->activity_sessions_count, i);
    if (activity_private_state()->activity_sessions_count) {
      pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[i], &empty_session,
                             sizeof(ActivitySession));
    }
  }
  pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[0], &empty_session,
                         sizeof(ActivitySession));

  // Add 3 sessions and delete from the middle
  ActivitySession a1 = walk_activity;
  a1.start_utc = 1;
  ActivitySession a2 = walk_activity;
  a2.start_utc = 2;
  ActivitySession a3 = walk_activity;
  a3.start_utc = 3;
  activity_sessions_prv_add_activity_session(&a1);
  activity_sessions_prv_add_activity_session(&a2);
  activity_sessions_prv_add_activity_session(&a3);
  pbl_test_assert_eq(activity_private_state()->activity_sessions_count, 3);

  activity_sessions_prv_delete_activity_session(&a2);
  pbl_test_assert_eq(activity_private_state()->activity_sessions_count, 2);
  pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[0], &a1,
                         sizeof(ActivitySession));
  pbl_test_assert_mem_eq(&activity_private_state()->activity_sessions[1], &a3,
                         sizeof(ActivitySession));
}

// ---------------------------------------------------------------------------------------
// Test that sessions are still logged after the clock was set into the future and corrected
PBL_TEST(activity, activity_sessions_logged_after_future_clock) {
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();

  struct pbl_tm start_tm = {
    // Jan 1, 2015, 10am
    .tm_hour = 10,
    .tm_mday = 1,
    .tm_mon = 0,
    .tm_year = 115
  };
  time_t utc_sec = pbl_mktime(&start_tm);
  pbl_realtime_set(utc_sec);

  // Sessions were logged while the clock was two years ahead
  const time_t future_utc = utc_sec + 2 * 365 * PBL_SEC_PER_DAY;
  ActivityState *state = activity_private_state();
  state->logged_sleep_activity_exit_at_utc = future_utc;
  state->logged_restful_sleep_activity_exit_at_utc = future_utc;
  state->logged_step_activity_exit_at_utc = future_utc;

  ActivitySession stale_walk = {
    .start_utc = future_utc - 60 * PBL_SEC_PER_MIN,
    .length_min = 30,
    .type = ActivitySessionType_Walk,
  };
  activity_sessions_prv_add_activity_session(&stale_walk);

  ActivitySession sleep_session = {
    .start_utc = utc_sec - 10 * PBL_SEC_PER_HOUR,
    .length_min = 7 * PBL_MIN_PER_HOUR,
    .type = ActivitySessionType_Sleep,
  };
  activity_sessions_prv_add_activity_session(&sleep_session);

  ActivitySession walk_session = {
    .start_utc = utc_sec - 60 * PBL_SEC_PER_MIN,
    .length_min = 30,
    .type = ActivitySessionType_Walk,
  };
  activity_sessions_prv_add_activity_session(&walk_session);

  state->sleep_data.cur_state = ActivitySleepStateAwake;
  prv_reset_captured_dls_data();
  prv_minute_sys_work_cb(nullptr);

  // Only the sessions that ended before now are logged
  pbl_test_assert_eq(s_num_dls_activity_records, 2);
  pbl_test_assert_eq(s_dls_activity_records[0].activity, ActivitySessionType_Sleep);
  pbl_test_assert_eq(s_dls_activity_records[1].activity, ActivitySessionType_Walk);
  pbl_test_assert_eq(state->logged_sleep_activity_exit_at_utc,
                     sleep_session.start_utc + sleep_session.length_min * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(state->logged_step_activity_exit_at_utc,
                     walk_session.start_utc + walk_session.length_min * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(state->logged_restful_sleep_activity_exit_at_utc, 0);
}

// ---------------------------------------------------------------------------------------
// Rebooting on the day DST ends, after the change, must keep today's metrics in today's slot.
PBL_TEST(activity, reboot_after_dst_end_keeps_today) {
  // America/Toronto, 2026 DST period: 2026-03-08 07:00Z .. 2026-11-01 06:00Z
  TimezoneInfo tz_info = {
    .tm_zone = "E*T",
    .dst_id = 1,
    .tm_gmtoff = -5 * PBL_SEC_PER_HOUR,
    .dst_start = 1772953200,
    .dst_end = 1793512800,
  };
  time_util_update_timezone(&tz_info, 0, 0);

  // 2026-11-01 00:30 EDT: the day's history is stamped while DST is still in effect
  activity_stop_tracking();
  fake_sys_work_callbacks_invoke_pending();
  pbl_realtime_set(1793507400);
  prv_activity_init_and_set_enabled(true);
  activity_start_tracking(false /*test_mode*/);
  fake_sys_work_callbacks_invoke_pending();
  activity_metrics_set_metric_exact(ActivityMetricStepCount, 1234);
  activity_stop_tracking();
  fake_sys_work_callbacks_invoke_pending();

  // After the change the stored period is 2027's, the clock service keeps 2026's as previous
  tz_info.dst_start = 1805007600;
  tz_info.dst_end = 1825567200;
  time_util_update_timezone(&tz_info, 1772953200, 1793512800);

  // 2026-11-01 14:22 EST: reboot
  pbl_realtime_set(1793560920);
  prv_activity_init_and_set_enabled(true);
  ASSERT_EQUAL_METRIC_HISTORY(ActivityMetricStepCount,
                              ((const uint32_t[ACTIVITY_HISTORY_DAYS]){1234, 0, 0, 0, 0, 0, 0}));
}
