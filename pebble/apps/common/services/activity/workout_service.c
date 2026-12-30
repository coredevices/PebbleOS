/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/testing.h>
#include <pbl/util/units.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/app.h>
#include <pebble/applib/health_service.h>
#include <pebble/apps/system/workout/utils.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/activity/activity_algorithm.h>
#include <pebble/services/activity/activity_calculators.h>
#include <pebble/services/activity/activity_insights.h>
#include <pebble/services/activity/activity_private.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/services/activity/hr_util.h>
#include <pebble/services/activity/stroke_counter.h>
#include <pebble/services/activity/workout_service.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/hrm/hrm_manager_private.h>
#include <pebble/services/time.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DECLARE(service_activity, CONFIG_SERVICE_ACTIVITY_LOG_LEVEL);

PBL_WIRE_CHANNEL_DEFINE(workout_chan);

#define WORKOUT_HR_READING_TS_EXPIRE              (PBL_SEC_PER_MIN)
#define WORKOUT_ENDED_HR_SUBSCRIPTION_TS_EXPIRE   (10 * PBL_SEC_PER_MIN)
#define WORKOUT_ACTIVE_HR_SUBSCRIPTION_TS_EXPIRE  (PBL_SEC_PER_HOUR)
#define WORKOUT_ABANDONED_NOTIFICATION_TIMEOUT_MS (55 * PBL_MSEC_PER_MIN)
#define WORKOUT_ABANDON_WORKOUT_TIMEOUT_MS        (5 * PBL_MSEC_PER_MIN)

// Number of recent raw BPM samples used to reject motion-driven spikes in the live workout HR.
// Small so it tracks real rapid changes (intervals) while still discarding single-sample outliers.
#define WORKOUT_HR_SMOOTH_N 3

//! Allocated when a Workout is started
typedef struct CurrentWorkoutData {
  ActivitySessionType type;

  time_t start_utc;
  time_t last_paused_utc;
  time_t duration_completed_pauses_s;

  int32_t duration_s;
  int32_t steps; // Strokes when swimming
  StrokeCounter stroke_counter;
  int32_t distance_m;
  // Pace
  // Active calories estimated from distance and from heart rate; the larger is reported, since
  // steps miss non-stepping effort and heart rate can be missing.
  int32_t active_calories;
  int32_t hr_active_calories;
  // Time hr_active_calories accounts for
  int32_t hr_active_time_s;
  int32_t current_bpm;
  time_t current_bpm_timestamp_ts; // Time since boot
  HRZone current_hr_zone;
  int32_t hr_zone_time_s[HRZoneCount];
  int32_t hr_samples_sum;
  int32_t hr_samples_count;

  // Ring of recent raw BPMs used to median-filter the live HR for display during movement.
  uint8_t bpm_ring[WORKOUT_HR_SMOOTH_N];
  uint8_t bpm_ring_count;
  uint8_t bpm_ring_head;

  // Step count total from the last HealthEventMovementUpdate
  int32_t last_event_step_count;
  time_t last_movement_event_time_ts;

  // Whether or not the current workout is paused
  bool paused;

  EventedTimerID workout_abandoned_timer;
} CurrentWorkoutData;

//! Persisted statically in RAM
typedef struct WorkoutServiceData {
  struct pbl_mutex s_workout_mutex;
  struct pbl_wallclock_work second_timer;
  time_t last_workout_end_ts;
  time_t frontend_last_opened_ts;
  HRMSessionRef hrm_session;

  CurrentWorkoutData *current_workout;
} WorkoutServiceData;

static WorkoutServiceData s_workout_data;

static void prv_lock(void) {
  pbl_mutex_lock(&s_workout_data.s_workout_mutex, PBL_FOREVER);
}

static void prv_unlock(void) {
  pbl_mutex_unlock(&s_workout_data.s_workout_mutex);
}

static void prv_frontend_event(void *data);

static void prv_put_event(WorkoutEventType e_type) {
  if ((e_type == WorkoutEvent_FrontendOpened) || (e_type == WorkoutEvent_FrontendClosed)) {
    // The abandoned workout timer must be handled from Main
    main_work_call(prv_frontend_event, (void *)(uintptr_t)e_type);
  }
  pbl_wire_publish(&workout_chan, (void *)(uintptr_t)e_type);
}

static int32_t prv_get_avg_hr(void) {
  if (!s_workout_data.current_workout->hr_samples_count) {
    return 0;
  }

  return PBL_DIV_ROUND_CLOSEST(s_workout_data.current_workout->hr_samples_sum,
                               s_workout_data.current_workout->hr_samples_count);
}

// Typical intensity, in tenths of a MET, of the workouts steps say little about, 0 for the others.
// From the 2024 Adult Compendium of Physical Activities (https://pacompendium.com).
static uint32_t prv_get_met_x10(ActivitySessionType type) {
  switch (type) {
    case ActivitySessionType_Cycling:
      return 70; // general
    case ActivitySessionType_Strength:
      return 35; // multiple exercises, 8-15 reps
    case ActivitySessionType_Swimming:
      return 58; // laps, slow or recreational
    case ActivitySessionType_Skiing:
      return 43; // light effort, as the time on lifts counts too
    case ActivitySessionType_Pickleball:
      return 45; // not listed, that of tennis doubles
    case ActivitySessionType_Tennis:
      return 68; // general, moderate effort
    case ActivitySessionType_Boxing:
      return 58; // punching bag
    case ActivitySessionType_Rowing:
      return 50; // machine, moderate effort
    default:
      return 0;
  }
}

static int32_t prv_get_active_calories(const CurrentWorkoutData *wrkt) {
  const uint32_t met_x10 = prv_get_met_x10(wrkt->type);
  if (met_x10) {
    // Heart rate when there is one, the typical intensity for the rest of the time
    const int32_t time_s = PBL_MAX(0, wrkt->duration_s - wrkt->hr_active_time_s);
    return wrkt->hr_active_calories +
           activity_private_compute_active_calories_from_met(met_x10, time_s * PBL_MSEC_PER_SEC);
  }
  return PBL_MAX(wrkt->active_calories, wrkt->hr_active_calories);
}

static void prv_update_duration(void) {
  // We can't just increment the time on a second callback because of the inaccuracy of our timer
  // system.
  // Instead, we keep track of a start_utc, paused_time, and last_paused_utc. With these
  // we can accurately keep track of the total duration of the workout.
  if (!workout_service_is_workout_ongoing()) {
    return;
  }

  time_t now_utc = pbl_realtime();

  time_t total_paused_time_s = s_workout_data.current_workout->duration_completed_pauses_s;
  if (workout_service_is_paused()) {
    const time_t duration_current_pause = now_utc - s_workout_data.current_workout->last_paused_utc;
    total_paused_time_s += duration_current_pause;
  }

  s_workout_data.current_workout->duration_s =
      now_utc - s_workout_data.current_workout->start_utc - total_paused_time_s;
}

static void prv_reset_hr_data(void) {
  const time_t now_ts = time_get_uptime_seconds();
  s_workout_data.current_workout->current_bpm = 0;
  s_workout_data.current_workout->current_hr_zone = HRZone_Zone0;
  s_workout_data.current_workout->current_bpm_timestamp_ts = now_ts;
  // Drop any buffered samples so a stale pre-off-wrist value can't leak back into the live HR.
  s_workout_data.current_workout->bpm_ring_count = 0;
  s_workout_data.current_workout->bpm_ring_head = 0;
}

#ifdef CONFIG_SERVICE_HRM
// Map a workout type onto the HR algorithm's activity scene, so it uses a motion-tuned model.
static HRMActivityScene prv_scene_for_workout_type(ActivitySessionType type) {
  switch (type) {
    case ActivitySessionType_Walk:
      return HRMActivityScene_Walk;
    case ActivitySessionType_Run:
      return HRMActivityScene_Run;
    case ActivitySessionType_Open:
    case ActivitySessionType_Cycling:
    case ActivitySessionType_Strength:
    case ActivitySessionType_Swimming:
    case ActivitySessionType_Skiing:
    case ActivitySessionType_Pickleball:
    case ActivitySessionType_Tennis:
    case ActivitySessionType_Boxing:
    case ActivitySessionType_Rowing:
      return HRMActivityScene_HighIntensity;
    default:
      return HRMActivityScene_Default;
  }
}
#endif // CONFIG_SERVICE_HRM

// Median of the last `count` raw BPMs in the ring (insertion order), used to discard motion spikes.
static uint8_t prv_median_bpm(uint8_t *ring, uint8_t count, uint8_t head) {
  uint8_t buf[WORKOUT_HR_SMOOTH_N];
  for (uint8_t i = 0; i < count; i++) {
    const uint8_t idx = (uint8_t)((head + WORKOUT_HR_SMOOTH_N - count + i) % WORKOUT_HR_SMOOTH_N);
    buf[i] = ring[idx];
  }
  for (uint8_t i = 1; i < count; i++) {
    const uint8_t v = buf[i];
    int8_t j = (int8_t)(i - 1);
    while (j >= 0 && buf[j] > v) {
      buf[j + 1] = buf[j];
      j--;
    }
    buf[j + 1] = v;
  }
  return buf[count / 2];
}

// ---------------------------------------------------------------------------------------
static void prv_handle_movement_update(HealthEventMovementUpdateData *event) {
  CurrentWorkoutData *wrkt_data = s_workout_data.current_workout;

  const int32_t new_event_steps = event->steps;
  const time_t now_ts = time_get_uptime_seconds();
  if (new_event_steps < wrkt_data->last_event_step_count) {
    PBL_LOG_WRN("Working out through midnight, resetting last_event_step_count");
    wrkt_data->last_event_step_count = 0;
  }

  if (!workout_service_is_paused()) {
    // Calculate the step delta
    const uint32_t delta_steps = new_event_steps - wrkt_data->last_event_step_count;
    if (wrkt_data->type != ActivitySessionType_Swimming) {
      wrkt_data->steps += delta_steps;
    }

    // Steps don't tell the distance of the other workouts
    if (prv_get_met_x10(wrkt_data->type) == 0) {
      // Calculate the distance delta
      const time_t delta_ms = (now_ts - wrkt_data->last_movement_event_time_ts) * PBL_MSEC_PER_SEC;
      const int32_t delta_distance_mm = activity_private_compute_distance_mm(delta_steps, delta_ms);
      wrkt_data->distance_m += (delta_distance_mm / PBL_MM_PER_M);

      // Calculate active calories
      const int32_t active_calories =
          activity_private_compute_active_calories(delta_distance_mm, delta_ms);
      wrkt_data->active_calories += active_calories;
    }
  }

  // Reset the last event count regardless of whether we are paused
  wrkt_data->last_event_step_count = new_event_steps;
  wrkt_data->last_movement_event_time_ts = now_ts;
}

static void prv_handle_heart_rate_update(HealthEventHeartRateUpdateData *event) {
  CurrentWorkoutData *wrkt_data = s_workout_data.current_workout;

  if (event->is_filtered) {
    // We don't care about median heart rate updates
    return;
  }

  if (event->off_wrist) {
    // Reset to zero for OffWrist readings
    prv_reset_hr_data();
  } else {
    const int prev_bpm_timestamp_ts = wrkt_data->current_bpm_timestamp_ts;
    const int32_t prev_bpm = wrkt_data->current_bpm;
    const uint8_t raw_bpm = event->current_bpm;

    // Every reading the algorithm outputs is used: confidence tends to stay low during motion,
    // so gating on it stalls the display for the whole workout. Low-confidence readings are
    // median-filtered over the last few samples to reject motion spikes; high-confidence ones
    // are taken directly (clearing the ring) so we don't lag rapid changes like interval surges.
    // The session average below still accumulates the raw value.
    if (event->confidence >= HRM_CONFIDENCE_HIGH) {
      wrkt_data->bpm_ring_count = 0;
      wrkt_data->bpm_ring_head = 0;
      wrkt_data->current_bpm = raw_bpm;
    } else {
      wrkt_data->bpm_ring[wrkt_data->bpm_ring_head] = raw_bpm;
      wrkt_data->bpm_ring_head = (uint8_t)((wrkt_data->bpm_ring_head + 1) % WORKOUT_HR_SMOOTH_N);
      if (wrkt_data->bpm_ring_count < WORKOUT_HR_SMOOTH_N) {
        wrkt_data->bpm_ring_count++;
      }
      wrkt_data->current_bpm =
          prv_median_bpm(wrkt_data->bpm_ring, wrkt_data->bpm_ring_count, wrkt_data->bpm_ring_head);
    }

    wrkt_data->current_hr_zone = hr_util_get_hr_zone(wrkt_data->current_bpm);
    wrkt_data->current_bpm_timestamp_ts = time_get_uptime_seconds();

    if (!workout_service_is_paused()) {
      // TODO: Maybe apply smoothing
      wrkt_data->hr_zone_time_s[wrkt_data->current_hr_zone] +=
          wrkt_data->current_bpm_timestamp_ts - prev_bpm_timestamp_ts;
      wrkt_data->hr_samples_count++;
      wrkt_data->hr_samples_sum += raw_bpm;

      // Credit the interval since the previous reading at that reading's rate. Skip it after a
      // reset (no previous reading) and cap it so a gap in readings isn't extrapolated.
      if (prev_bpm != 0) {
        const time_t interval_s =
            PBL_MIN(wrkt_data->current_bpm_timestamp_ts - prev_bpm_timestamp_ts,
                    WORKOUT_HR_READING_TS_EXPIRE);
        wrkt_data->hr_active_calories += activity_private_compute_active_calories_from_hr(
            prev_bpm, interval_s * PBL_MSEC_PER_SEC);
        wrkt_data->hr_active_time_s += interval_s;
      }
    }
  }
  return;
}

// ---------------------------------------------------------------------------------------
bool workout_service_is_workout_type_supported(ActivitySessionType type) {
  return type >= ActivitySessionType_Walk && type < ActivitySessionTypeCount;
}

// ---------------------------------------------------------------------------------------
PBL_T_STATIC void prv_abandon_workout_timer_callback(void *unused) {
  workout_service_stop_workout();
}

// ---------------------------------------------------------------------------------------
PBL_T_STATIC void prv_abandoned_notification_timer_callback(void *unused) {
  workout_utils_send_abandoned_workout_notification();

  s_workout_data.current_workout->workout_abandoned_timer = evented_timer_register(
      WORKOUT_ABANDON_WORKOUT_TIMEOUT_MS, false, prv_abandon_workout_timer_callback, nullptr);
}

// ---------------------------------------------------------------------------------------
PBL_T_STATIC void prv_workout_timer_cb(struct pbl_work *work) {
  // This runs on the high priority work queue, which has a watchdog. The workout mutex
  // can be held by paths that block on flash (e.g. stop_workout pushing the
  // session notification), so a blocking lock here can trip the watchdog and
  // reboot the watch. The cb is purely advisory (duration tick / HR aging),
  // so if the lock is contended just skip this tick — the next one catches up.
  if (pbl_mutex_lock(&s_workout_data.s_workout_mutex, PBL_NO_WAIT) != 0) {
    return;
  }

  if (s_workout_data.current_workout) {
    prv_update_duration();

    const time_t now_ts = time_get_uptime_seconds();
    const time_t age_hr_s = now_ts - s_workout_data.current_workout->current_bpm_timestamp_ts;
    if (s_workout_data.current_workout->current_bpm != 0 &&
        age_hr_s >= WORKOUT_HR_READING_TS_EXPIRE) {
      prv_reset_hr_data();
    }
  }
  prv_unlock();
}

// ---------------------------------------------------------------------------------------
void workout_service_health_event_handler(const struct health_event *event) {
  prv_lock();
  {
    if (!s_workout_data.current_workout) {
      goto unlock;
    }
    if (event->type == HealthEventMovementUpdate) {
      HealthEventMovementUpdateData movement_update = event->data.movement_update;
      prv_handle_movement_update(&movement_update);
    } else if (event->type == HealthEventHeartRateUpdate) {
      HealthEventHeartRateUpdateData heart_rate_update = event->data.heart_rate_update;
      prv_handle_heart_rate_update(&heart_rate_update);
    }
  }
unlock:
  prv_unlock();
}

// ---------------------------------------------------------------------------------------
void workout_service_handle_accel(const AccelRawData *samples, uint32_t num_samples) {
  prv_lock();
  CurrentWorkoutData *wrkt = s_workout_data.current_workout;
  if (wrkt && wrkt->type == ActivitySessionType_Swimming && !wrkt->paused) {
    wrkt->steps += stroke_counter_process(&wrkt->stroke_counter, samples, num_samples);
  }
  prv_unlock();
}

// ---------------------------------------------------------------------------------------
static void prv_activity_tracking(void *started, void *context) {
  // workout_service_pause_workout is a no-op when no workout is ongoing,
  // so let it do the check under the lock rather than racing it here.
  if (!(bool)(uintptr_t)started) {
    workout_service_pause_workout(true);
  }
}

static struct pbl_wire_subscriber s_activity_tracking_subscriber = {
  .chan = &activity_tracking_chan,
  .fn = prv_activity_tracking,
};

// ---------------------------------------------------------------------------------------
static void prv_frontend_event(void *data) {
  const WorkoutEventType type = (WorkoutEventType)(uintptr_t)data;
  prv_lock();
  {
    if (!s_workout_data.current_workout) {
      goto unlock;
    }
    if (type == WorkoutEvent_FrontendOpened) {
      evented_timer_cancel(s_workout_data.current_workout->workout_abandoned_timer);
    } else if (type == WorkoutEvent_FrontendClosed) {
      s_workout_data.current_workout->workout_abandoned_timer =
          evented_timer_register(WORKOUT_ABANDONED_NOTIFICATION_TIMEOUT_MS, false,
                                 prv_abandoned_notification_timer_callback, nullptr);
    }
  }
unlock:
  prv_unlock();
}

// ---------------------------------------------------------------------------------------
static void prv_health_event(void *id, void *context) {
  struct health_event event;
  if (sys_health_events_get(id, &event) == 0) {
    workout_service_health_event_handler(&event);
  }
}

static struct pbl_wire_subscriber s_health_event_subscriber = {
  .chan = &health_event_chan,
  .fn = prv_health_event,
};

void workout_service_init(void) {
  pbl_mutex_init(&s_workout_data.s_workout_mutex);
  pbl_wallclock_work_init(&s_workout_data.second_timer, prv_workout_timer_cb);
  pbl_wire_subscribe(&s_health_event_subscriber);
  pbl_wire_subscribe(&s_activity_tracking_subscriber);
}

// FIXME: We should probably handle this on SysWorkq and not use the official app subscription
void workout_service_frontend_opened(void) {
  PBL_ASSERT_TASK(PebbleTask_App);
  prv_lock();
  {
#ifdef CONFIG_SERVICE_HRM
    s_workout_data.hrm_session =
        sys_hrm_manager_app_subscribe(app_get_app_id(), 1, 0, HRMFeature_BPM);
#endif // CONFIG_SERVICE_HRM
    s_workout_data.frontend_last_opened_ts = time_get_uptime_seconds();
    prv_put_event(WorkoutEvent_FrontendOpened);
  }
  prv_unlock();
}

// ---------------------------------------------------------------------------------------
// FIXME: We should probably handle this on SysWorkq and not use the official app subscription
void workout_service_frontend_closed(void) {
  PBL_ASSERT_TASK(PebbleTask_App);
  prv_lock();
  {
#ifdef CONFIG_SERVICE_HRM
    int32_t hr_time_left;

    if (workout_service_is_workout_ongoing()) {
      // The workout app can be closed without stopping the workout. In this scenario keep
      // collecting HR data until so much time has passed that it is assumed the user has forgotten
      // about the workout
      hr_time_left = WORKOUT_ACTIVE_HR_SUBSCRIPTION_TS_EXPIRE;
    } else if (s_workout_data.frontend_last_opened_ts >= s_workout_data.last_workout_end_ts) {
      // If the app was opened and closed without starting a workout, turn the HR sensor off
      hr_time_left = 0;
    } else if (activity_prefs_get_hrm_measurement_interval() == HRMonitoringInterval_Disabled) {
      // Background HR monitoring is off, so the user expects the sensor to run only while an
      // activity is in progress. The workout is over, so skip the recovery window entirely.
      hr_time_left = 0;
    } else {
      // We have ended a workout while the app was open. Make sure to keep the HR sensor on for at
      // least a little bit after the workout is finished
      const time_t now_ts = time_get_uptime_seconds();
      const time_t time_since_workout = (now_ts - s_workout_data.last_workout_end_ts);

      // After a workout has finished, keep the HR sensor on for a bit to capture the user's HR
      // returning to a normal level.
      hr_time_left = WORKOUT_ENDED_HR_SUBSCRIPTION_TS_EXPIRE - time_since_workout;
    }

    if (hr_time_left > 0) {
      // Still some time left. Set a subscription with an expiration
      s_workout_data.hrm_session =
          sys_hrm_manager_app_subscribe(app_get_app_id(), 1, hr_time_left, HRMFeature_BPM);
    } else if (s_workout_data.hrm_session != HRM_INVALID_SESSION_REF) {
      // No time left. Kill the subscription
      sys_hrm_manager_unsubscribe(s_workout_data.hrm_session);
      s_workout_data.hrm_session = HRM_INVALID_SESSION_REF;
    }
#endif // CONFIG_SERVICE_HRM

    prv_put_event(WorkoutEvent_FrontendClosed);
  }
  prv_unlock();
}

// ---------------------------------------------------------------------------------------
bool workout_service_start_workout(ActivitySessionType type) {
  bool rv = true;
  prv_lock();
  {
    if (!workout_service_is_workout_type_supported(type)) {
      rv = false;
      goto unlock;
    }

    if (workout_service_is_workout_ongoing()) {
      PBL_LOG_WRN("Only 1 workout at a time is supported");
      rv = false;
      goto unlock;
    }

    // Before starting this new session we need to deal with any in progress sessions
    uint32_t num_sessions = ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT;
    ActivitySession *sessions =
        pbl_zalloc_check(sizeof(ActivitySession) * ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT);
    activity_get_sessions(&num_sessions, sessions);
    for (unsigned i = 0; i < num_sessions; i++) {
      // End and save any automatically detected ongoing sessions
      if (sessions[i].ongoing) {
        sessions[i].ongoing = false;
        activity_sessions_prv_add_activity_session(&sessions[i]);
      }
    }
    pbl_free(sessions);

    s_workout_data.current_workout = pbl_zalloc_check(sizeof(CurrentWorkoutData));
    s_workout_data.current_workout->type = type;
    s_workout_data.current_workout->start_utc = pbl_realtime();
    s_workout_data.current_workout->current_bpm_timestamp_ts = time_get_uptime_seconds();
    // Initialize all of our initial values for keeping track of metrics
    activity_get_metric(ActivityMetricStepCount, 1,
                        &s_workout_data.current_workout->last_event_step_count);
    s_workout_data.current_workout->last_movement_event_time_ts = time_get_uptime_seconds();

    // FIXME: This probably doesn't need to be on a timer. We can just flush out a new time on each
    // API function call
    pbl_wallclock_work_start(&pbl_sys_workq_high, &s_workout_data.second_timer, 1, 1);

    // Finally tell our algorithm it should stop automatically tracking activities
    activity_algorithm_enable_activity_tracking(false /* disable */);

#ifdef CONFIG_SERVICE_HRM
    // Ensure an unbounded 1-second subscription: a previous workout in the same app session may
    // have set a recovery expiration or already expired/unsubscribed.
    if (s_workout_data.hrm_session == HRM_INVALID_SESSION_REF ||
        !sys_hrm_manager_set_update_interval(s_workout_data.hrm_session, 1, 0)) {
      s_workout_data.hrm_session =
          sys_hrm_manager_app_subscribe(app_get_app_id(), 1, 0, HRMFeature_BPM);
    }
    // Switch the HR algorithm to a motion-tuned model for this workout type. Auto activity tracking
    // is disabled above, so there's no competing scene source while the workout runs.
    hrm_manager_set_activity_scene(prv_scene_for_workout_type(type));
#endif

    PBL_LOG_INFO("Starting a workout with type: %d", type);
    prv_put_event(WorkoutEvent_Started);
  }
unlock:
  prv_unlock();
  return rv;
}

// ---------------------------------------------------------------------------------------
bool workout_service_pause_workout(bool should_be_paused) {
  bool rv = false;
  prv_lock();
  {
    if (!s_workout_data.current_workout) {
      PBL_LOG_WRN("Workout (un)pause requested but no workout in progress");
      goto unlock;
    }

    CurrentWorkoutData *wrkt_data = s_workout_data.current_workout;

    if (wrkt_data->paused == should_be_paused) {
      // If no change in state, return early and successful
      rv = true;
      goto unlock;
    }

    if (wrkt_data->paused) {
      // We are paused and want to unpause. Add the in progress pause time to the total
      wrkt_data->duration_completed_pauses_s += (pbl_realtime() - wrkt_data->last_paused_utc);
    } else {
      // We are unpaused and want to pause. Set the last_paused_utc timestamp
      wrkt_data->last_paused_utc = pbl_realtime();
    }

    wrkt_data->paused = should_be_paused;

    // Update the global duration since we have changed the pause state
    prv_update_duration();
    PBL_LOG_INFO("Paused a workout with type: %d", wrkt_data->type);
    prv_put_event(WorkoutEvent_Paused);
    rv = true;
  }
unlock:
  prv_unlock();
  return rv;
}

// ---------------------------------------------------------------------------------------
bool workout_service_stop_workout(void) {
  bool save_session = false;
  ActivitySession session_to_save;
  int32_t avg_hr_to_save = 0;
  int32_t hr_zone_time_s_to_save[HRZoneCount];

  prv_lock();
  {
    if (!workout_service_is_workout_ongoing()) {
      PBL_LOG_WRN("No workout in progress");
      prv_unlock();
      return false;
    }

    CurrentWorkoutData *wrkt = s_workout_data.current_workout;

    // Snapshot the session data so we can persist it after dropping the
    // workout mutex. activity_insights_push_activity_session_notification
    // creates a notification (blob_db flash write) that can take long enough
    if (wrkt->duration_s >= PBL_SEC_PER_MIN) {
      const time_t len_min =
          PBL_MIN(ACTIVITY_SESSION_MAX_LENGTH_MIN, wrkt->duration_s / PBL_SEC_PER_MIN);
      session_to_save = (ActivitySession){
        .type = wrkt->type,
        .start_utc = wrkt->start_utc,
        .length_min = len_min,
        .ongoing = false,
        .manual = true,
        .step_data.steps = PBL_MIN(wrkt->steps, UINT16_MAX),
        .step_data.distance_meters = wrkt->distance_m,
        .step_data.active_kcalories =
            PBL_DIV_ROUND_CLOSEST(prv_get_active_calories(wrkt), ACTIVITY_CALORIES_PER_KCAL),
        .step_data.resting_kcalories = PBL_DIV_ROUND_CLOSEST(
            activity_private_compute_resting_calories(len_min), ACTIVITY_CALORIES_PER_KCAL),
      };
      avg_hr_to_save = prv_get_avg_hr();
      memcpy(hr_zone_time_s_to_save, wrkt->hr_zone_time_s, sizeof(hr_zone_time_s_to_save));
      s_workout_data.last_workout_end_ts = time_get_uptime_seconds();
      save_session = true;
    }

    pbl_wallclock_work_stop(&s_workout_data.second_timer);

    // Re-enable automatic activity tracking
    activity_algorithm_enable_activity_tracking(true /* enable */);

#ifdef CONFIG_SERVICE_HRM
    if (s_workout_data.hrm_session != HRM_INVALID_SESSION_REF) {
      if (save_session &&
          activity_prefs_get_hrm_measurement_interval() != HRMonitoringInterval_Disabled) {
        // The workout app holds an unbounded 1-second HR subscription while open. Now that the
        // workout has ended, start the post-workout recovery countdown immediately so HR sampling
        // drops back to the user's preferred rate within a bounded window, regardless of when the
        // app actually exits.
        sys_hrm_manager_set_update_interval(s_workout_data.hrm_session, 1,
                                            WORKOUT_ENDED_HR_SUBSCRIPTION_TS_EXPIRE);
      } else {
        sys_hrm_manager_unsubscribe(s_workout_data.hrm_session);
        s_workout_data.hrm_session = HRM_INVALID_SESSION_REF;
      }
    }
    // Back to the general-purpose HR model now that the workout is over.
    hrm_manager_set_activity_scene(HRMActivityScene_Default);
#endif // CONFIG_SERVICE_HRM

    PBL_LOG_INFO("Stopping a workout with type: %d", wrkt->type);
    prv_put_event(WorkoutEvent_Stopped);

    pbl_free(s_workout_data.current_workout);
    s_workout_data.current_workout = nullptr;
  }
  prv_unlock();

  if (save_session) {
    activity_sessions_prv_add_activity_session(&session_to_save);
    activity_insights_push_activity_session_notification(pbl_realtime(), &session_to_save,
                                                         avg_hr_to_save, hr_zone_time_s_to_save);
  }

  return true;
}

// ---------------------------------------------------------------------------------------
bool workout_service_is_workout_ongoing(void) {
  prv_lock();
  bool rv = (s_workout_data.current_workout != nullptr);
  prv_unlock();
  return rv;
}

// ---------------------------------------------------------------------------------------
bool workout_service_takeover_activity_session(ActivitySession *session) {
  bool rv = true;
  prv_lock();
  {
    if (!workout_service_is_workout_type_supported(session->type)) {
      rv = false;
      goto unlock;
    }

    ActivitySession session_copy = *session;

    // Remove the session from out list of sessions so it doesn't get counted twice
    activity_sessions_prv_delete_activity_session(session);

    // Start a new workout
    if (!workout_service_start_workout(session_copy.type)) {
      rv = false;
      goto unlock;
    }

    // Update the new workout to mirror the session we took over
    s_workout_data.current_workout->start_utc = session_copy.start_utc;
    s_workout_data.current_workout->duration_s = session_copy.length_min * PBL_SEC_PER_MIN;
    s_workout_data.current_workout->steps = session_copy.step_data.steps;
    s_workout_data.current_workout->distance_m = session_copy.step_data.distance_meters;
    s_workout_data.current_workout->active_calories =
        session_copy.step_data.active_kcalories * ACTIVITY_CALORIES_PER_KCAL;
    s_workout_data.current_workout->hr_active_calories =
        s_workout_data.current_workout->active_calories;
  }
unlock:
  prv_unlock();
  return rv;
}

// ---------------------------------------------------------------------------------------
bool workout_service_is_paused(void) {
  prv_lock();
  bool rv = (workout_service_is_workout_ongoing() && s_workout_data.current_workout->paused);
  prv_unlock();
  return rv;
}

// ---------------------------------------------------------------------------------------
bool workout_service_get_current_workout_type(ActivitySessionType *type_out) {
  bool rv = true;
  prv_lock();
  if (!type_out || !workout_service_is_workout_ongoing()) {
    rv = false;
  } else {
    if (type_out) {
      *type_out = s_workout_data.current_workout->type;
    }
  }
  prv_unlock();
  return rv;
}

// ---------------------------------------------------------------------------------------
bool workout_service_get_current_workout_info(int32_t *steps_out, int32_t *duration_s_out,
                                              int32_t *distance_m_out, int32_t *current_bpm_out,
                                              HRZone *current_hr_zone_out) {
  bool rv = true;
  prv_lock();
  {
    if (!workout_service_is_workout_ongoing()) {
      rv = false;
    } else {
      if (steps_out) {
        *steps_out = s_workout_data.current_workout->steps;
      }
      if (duration_s_out) {
        *duration_s_out = s_workout_data.current_workout->duration_s;
      }
      if (distance_m_out) {
        *distance_m_out = s_workout_data.current_workout->distance_m;
      }
      if (current_bpm_out) {
        *current_bpm_out = s_workout_data.current_workout->current_bpm;
      }
      if (current_hr_zone_out) {
        *current_hr_zone_out = s_workout_data.current_workout->current_hr_zone;
      }
    }
  }
  prv_unlock();
  return rv;
}

bool workout_service_get_current_workout_metrics(WorkoutServiceMetrics *metrics_out) {
  if (!metrics_out) {
    return false;
  }

  prv_lock();
  const CurrentWorkoutData *wrkt = s_workout_data.current_workout;
  if (wrkt) {
    *metrics_out = (WorkoutServiceMetrics){
      .steps = wrkt->steps,
      .duration_s = wrkt->duration_s,
      .distance_m = wrkt->distance_m,
      .current_bpm = wrkt->current_bpm,
      .current_hr_zone = wrkt->current_hr_zone,
      .hr_samples = wrkt->hr_samples_count,
      .avg_bpm = prv_get_avg_hr(),
      .active_kcal =
          PBL_DIV_ROUND_CLOSEST(prv_get_active_calories(wrkt), ACTIVITY_CALORIES_PER_KCAL),
    };
    memcpy(metrics_out->hr_zone_time_s, wrkt->hr_zone_time_s, sizeof(wrkt->hr_zone_time_s));
  }
  prv_unlock();
  return wrkt != nullptr;
}

#if UNITTEST
bool workout_service_get_avg_hr(int32_t *avg_hr_out) {
  if (!avg_hr_out || !workout_service_is_workout_ongoing()) {
    return false;
  }

  *avg_hr_out = prv_get_avg_hr();
  return true;
}

bool workout_service_get_current_workout_hr_zone_time(int32_t *hr_zone_time_s_out) {
  if (!hr_zone_time_s_out || !workout_service_is_workout_ongoing()) {
    return false;
  }

  prv_lock();
  {
    hr_zone_time_s_out[HRZone_Zone0] = s_workout_data.current_workout->hr_zone_time_s[HRZone_Zone0];
    hr_zone_time_s_out[HRZone_Zone1] = s_workout_data.current_workout->hr_zone_time_s[HRZone_Zone1];
    hr_zone_time_s_out[HRZone_Zone2] = s_workout_data.current_workout->hr_zone_time_s[HRZone_Zone2];
    hr_zone_time_s_out[HRZone_Zone3] = s_workout_data.current_workout->hr_zone_time_s[HRZone_Zone3];
  }
  prv_unlock();
  return true;
}

void workout_service_get_active_kcalories(int32_t *active) {
  if (workout_service_is_workout_ongoing()) {
    *active = PBL_DIV_ROUND_CLOSEST(prv_get_active_calories(s_workout_data.current_workout),
                                    ACTIVITY_CALORIES_PER_KCAL);
  }
}

void workout_service_reset(void) {
  pbl_wallclock_work_stop(&s_workout_data.second_timer);
  if (s_workout_data.current_workout) {
    pbl_free(s_workout_data.current_workout);
  }
  s_workout_data = (WorkoutServiceData){};
}
#endif
