/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/timezone.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/applib/data_logging.h>
#include <pebble/applib/health_service.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_algorithm.h>
#include <pebble/services/activity/activity_insights.h>
#include <pebble/services/activity/activity_private.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/services/activity/health_permission.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/time.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DECLARE(service_activity, CONFIG_SERVICE_ACTIVITY_LOG_LEVEL);

// ------------------------------------------------------------------------------------
// Figure out the cutoff times for sleep and step activities for today given the current time
static void prv_get_earliest_end_times_utc(time_t utc_sec, time_t *sleep_earliest_end_utc,
                                           time_t *step_earliest_end_utc) {
  time_t start_of_today_utc = time_util_get_midnight_of(utc_sec);
  int last_sleep_second_of_day = ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY * PBL_SEC_PER_MIN;
  *sleep_earliest_end_utc = start_of_today_utc - (PBL_SEC_PER_DAY - last_sleep_second_of_day);
  *step_earliest_end_utc = start_of_today_utc;
}

// ------------------------------------------------------------------------------------
// Remove all activity sessions that are older than "today", those that are invalid because they
// are in the future, and optionally those that are still ongoing.
void activity_sessions_prv_remove_out_of_range_activity_sessions(time_t utc_sec,
                                                                 bool remove_ongoing) {
  ActivityState *state = activity_private_state();
  uint16_t num_sessions_to_clear = 0;
  uint16_t *session_entries = &state->activity_sessions_count;
  ActivitySession *sessions = state->activity_sessions;

  // Figure out the cutoff times for sleep and step activities
  time_t sleep_earliest_end_utc;
  time_t step_earliest_end_utc;
  prv_get_earliest_end_times_utc(utc_sec, &sleep_earliest_end_utc, &step_earliest_end_utc);

  for (uint32_t i = 0; i < *session_entries; i++) {
    time_t end_utc;
    if (activity_sessions_prv_is_sleep_activity(sessions[i].type)) {
      end_utc = sleep_earliest_end_utc;
    } else {
      end_utc = step_earliest_end_utc;
    }

    // See if we should keep this activity
    time_t end_time = sessions[i].start_utc + (sessions[i].length_min * PBL_SEC_PER_MIN);
    if ((end_time >= end_utc) && (end_time <= utc_sec) &&
        (!remove_ongoing || !sessions[i].ongoing)) {
      // Keep it
      continue;
    }

    // This one needs to be removed
    uint32_t remaining = *session_entries - i - 1;
    memmove(&sessions[i], &sessions[i + 1], remaining * sizeof(*sessions));
    (*session_entries)--;
    num_sessions_to_clear++;
    i--;
  }

  // Zero out unused sessions at end. This is important because when we re-init from stored
  // settings, we detect the number of sessions we have by checking for non-zero ones
  memset(&sessions[*session_entries], 0, num_sessions_to_clear * sizeof(ActivitySession));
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
    case ActivitySessionType_Skiing:
    case ActivitySessionType_Pickleball:
    case ActivitySessionType_Tennis:
    case ActivitySessionType_Boxing:
    case ActivitySessionType_Rowing:
      return false;
    case ActivitySessionType_None:
    case ActivitySessionTypeCount:
      break;
  }
  pbl_panic();
}

// ------------------------------------------------------------------------------------
// Return true if this is a valid activity session
static bool prv_is_valid_activity_session(ActivitySession *session) {
  // Make sure the type is valid
  switch (session->type) {
    case ActivitySessionType_Sleep:
    case ActivitySessionType_RestfulSleep:
    case ActivitySessionType_Nap:
    case ActivitySessionType_RestfulNap:
    case ActivitySessionType_Walk:
    case ActivitySessionType_Run:
    case ActivitySessionType_Open:
    case ActivitySessionType_Cycling:
    case ActivitySessionType_Strength:
    case ActivitySessionType_Swimming:
    case ActivitySessionType_Skiing:
    case ActivitySessionType_Pickleball:
    case ActivitySessionType_Tennis:
    case ActivitySessionType_Boxing:
    case ActivitySessionType_Rowing:
      break;
    case ActivitySessionType_None:
    case ActivitySessionTypeCount:
      PBL_LOG_WRN("Invalid activity type: %d", (int)session->type);
      return false;
  }

  // The length must be reasonable
  if (session->length_min > ACTIVITY_SESSION_MAX_LENGTH_MIN) {
    PBL_LOG_WRN("Invalid duration: %" PRIu16 " ", session->length_min);
    return false;
  }

  // The flags must be valid
  if (session->reserved != 0) {
    PBL_LOG_WRN("Invalid flags: %d", (int)session->reserved);
    return false;
  }

  return true;
}

// ------------------------------------------------------------------------------------
// Return true if two activity sessions are equal in their type and start time
// @param[in] session_a ptr to first session
// @param[in] session_b ptr to second session
// @param[in] any_sleep if true, a match occurs if session_a and session_b are both sleep
//              activities, even if they are different types of sleep
static bool prv_activity_sessions_equal(ActivitySession *session_a, ActivitySession *session_b,
                                        bool any_sleep) {
  bool type_matches;

  const bool a_is_sleep = activity_sessions_prv_is_sleep_activity(session_a->type);
  const bool b_is_sleep = activity_sessions_prv_is_sleep_activity(session_b->type);

  if (any_sleep && a_is_sleep && b_is_sleep) {
    type_matches = true;
  } else {
    type_matches = (session_a->type == session_b->type);
  }

  return type_matches && (session_a->start_utc == session_b->start_utc);
}

// ------------------------------------------------------------------------------------
// Register a new activity. Called by the algorithm code when it detects a new activity.
// If we already have this activity registered, it is updated.
void activity_sessions_prv_add_activity_session(ActivitySession *session) {
  ActivityState *state = activity_private_state();
  pbl_mutex_lock(&state->mutex, PBL_FOREVER);
  {
    if (!session->ongoing) {
      state->need_activities_saved = true;
    }

    // Modifying a sleep session?
    if (activity_sessions_prv_is_sleep_activity(session->type)) {
      state->sleep_sessions_modified = true;
    }

    // If this is an existing activity, update it
    ActivitySession *stored_session = state->activity_sessions;
    for (uint16_t i = 0; i < state->activity_sessions_count; i++, stored_session++) {
      if (prv_activity_sessions_equal(session, stored_session, true /*any_sleep*/)) {
        state->activity_sessions[i] = *session;
        goto unlock;
      }
    }

    // If no more room, fail
    if (state->activity_sessions_count >= ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT) {
      PBL_LOG_WRN("No more room for additional activities");
      goto unlock;
    }

    // Add this activity in
    PBL_LOG_INFO("Adding activity session %d, start_time: %" PRIu32, (int)session->type,
                 (uint32_t)session->start_utc);
    state->activity_sessions[state->activity_sessions_count++] = *session;
  }
unlock:
  pbl_mutex_unlock(&state->mutex);
}

// ------------------------------------------------------------------------------------
// Delete an ongoing activity. Called by the algorithm code when it decides that an activity
// that was previously ongoing should not be registered after all.
void activity_sessions_prv_delete_activity_session(ActivitySession *session) {
  ActivityState *state = activity_private_state();
  pbl_mutex_lock(&state->mutex, PBL_FOREVER);
  {
    // Look for this activity
    int found_session_idx = -1;
    ActivitySession *stored_session = state->activity_sessions;
    for (uint16_t i = 0; i < state->activity_sessions_count; i++, stored_session++) {
      if (prv_activity_sessions_equal(session, stored_session, false /*any_sleep*/)) {
        found_session_idx = i;
        break;
      }
    }

    // If session not found, do nothing
    if (found_session_idx < 0) {
      PBL_LOG_WRN("Session to delete not found");
      goto unlock;
    }

    // The session we are deleting must be ongoing
    PBL_ASSERT(stored_session->ongoing, "Only ongoing sessions can be deleted");

    // Remove this session
    int num_to_move = state->activity_sessions_count - found_session_idx - 1;
    PBL_ASSERTN(num_to_move >= 0);
    if (num_to_move == 0) {
      memset(&state->activity_sessions[found_session_idx], 0, sizeof(ActivitySession));
    } else {
      memmove(&state->activity_sessions[found_session_idx],
              &state->activity_sessions[found_session_idx + 1],
              num_to_move * sizeof(ActivitySession));
    }
    state->activity_sessions_count--;
  }
unlock:
  pbl_mutex_unlock(&state->mutex);
}

// --------------------------------------------------------------------------------------------
// Send an activity session (including sleep sessions) to data logging
void activity_sessions_prv_send_activity_session_to_data_logging(ActivitySession *session) {
  ActivityState *state = activity_private_state();
  time_t start_local = pbl_tz_utc_to_local(session->start_utc);
  ActivitySessionDataLoggingRecord dls_record = {
    .version = ACTIVITY_SESSION_LOGGING_VERSION,
    .size = sizeof(ActivitySessionDataLoggingRecord),
    .activity = session->type,
    .utc_to_local = start_local - session->start_utc,
    .start_utc = (uint32_t)session->start_utc,
    .elapsed_sec = session->length_min * PBL_SEC_PER_MIN,
  };
  if (activity_sessions_prv_is_sleep_activity(session->type)) {
    dls_record.sleep_data = session->sleep_data;
  } else {
    dls_record.step_data = session->step_data;
  }

  if (state->activity_dls_session == nullptr) {
    // We don't need to be buffered since we are logging from the background work queue and this
    // saves having to allocate another buffer from the kernel heap.
    const bool buffered = false;
    const bool resume = false;
    Uuid system_uuid = UUID_SYSTEM;
    state->activity_dls_session = dls_create(DlsSystemTagActivitySession, DATA_LOGGING_BYTE_ARRAY,
                                             sizeof(dls_record), buffered, resume, &system_uuid);
    if (!state->activity_dls_session) {
      PBL_LOG_WRN("Error creating activity DLS session");
      return;
    }
  }

  // Log the record
  DataLoggingResult result = dls_log(state->activity_dls_session, &dls_record, 1);
  if (result != DATA_LOGGING_SUCCESS) {
    PBL_LOG_WRN("Error %" PRIi32 " while logging activity to DLS", (int32_t)result);
  }
  PBL_LOG_INFO("Logging activity event %d, start_time: %" PRIu32
               ", "
               "elapsed_min: %" PRIu16 ", end_time: %" PRIu32 " ",
               (int)session->type, (uint32_t)session->start_utc, session->length_min,
               (uint32_t)session->start_utc + (session->length_min * PBL_SEC_PER_MIN));
}

// This structure holds stats we collected from going through a list of sleep sessions. It is
// filled in by prv_compute_sleep_stats
typedef struct {
  ActivityScalarStore total_minutes;
  ActivityScalarStore restful_minutes;
  time_t enter_utc;          // When we entered sleep
  time_t today_exit_utc;     // last exit time for today, for regular sleep only
  time_t last_exit_utc;      // last exit time (sleep or nap, ignoring "today" boundary)
  time_t last_deep_exit_utc; // last deep sleep exit time (sleep or nap, ignoring "today" boundary)
  uint32_t last_session_len_sec;
} ActivitySleepStats;

// --------------------------------------------------------------------------------------------
// Goes through a list of activity sessions and collect sleep stats
// @param[in] now_utc the UTC time when the activity sessions were computed
// @param[in] min_end_utc Only include sleep sessions that end AFTER this time
// @param[in] max_end_utc Only include sleep sessions that end BEFORE this time
// @param[in] last_processed_utc When activity sessions were computed, this is the UTC of the
//        most recent minute we had access to when activities were computed.
// @param[out] stats this structure is filled in with the sleep stats
// @return True if there were sleep session, False if not
static bool prv_compute_sleep_stats(time_t now_utc, time_t min_end_utc, time_t max_end_utc,
                                    ActivitySleepStats *stats) {
  ActivityState *state = activity_private_state();
  *stats = (ActivitySleepStats){};

  bool rv = false;

  // Iterate through the sleep sessions, accumulating the total sleep minutes, total
  // restful minutes, sleep enter time, and sleep exit time.
  ActivitySession *session = state->activity_sessions;
  for (uint32_t i = 0; i < state->activity_sessions_count; i++, session++) {
    // Get info on this session
    stats->last_session_len_sec = session->length_min * PBL_SEC_PER_MIN;
    time_t session_exit_utc = session->start_utc + stats->last_session_len_sec;

    // Skip if it ended too early
    if (session_exit_utc < min_end_utc) {
      continue;
    }

    if ((session->type == ActivitySessionType_Sleep) ||
        (session->type == ActivitySessionType_Nap)) {
      rv = true;
      // Accumulate sleep container stats
      if (session_exit_utc <= max_end_utc) {
        stats->total_minutes += session->length_min;
      }
      // Only regular sleep (not naps) should affect the enter and exit times
      if (session->type == ActivitySessionType_Sleep) {
        stats->enter_utc = (stats->enter_utc != 0) ? PBL_MIN(session->start_utc, stats->enter_utc)
                                                   : session->start_utc;
        if ((session_exit_utc > stats->today_exit_utc) && (session_exit_utc <= max_end_utc)) {
          stats->today_exit_utc = session_exit_utc;
        }
      }
      stats->last_exit_utc = PBL_MAX(session_exit_utc, stats->last_exit_utc);
    } else if ((session->type == ActivitySessionType_RestfulSleep) ||
               (session->type == ActivitySessionType_RestfulNap)) {
      if (session_exit_utc <= max_end_utc) {
        // Accumulate restful sleep stats
        stats->restful_minutes += session->length_min;
      }
      stats->last_deep_exit_utc = PBL_MAX(stats->last_deep_exit_utc, session_exit_utc);
    }
  }

  return rv;
}

// --------------------------------------------------------------------------------------------
// Goes through a list of activity sessions and updates our sleep totals in the metrics
// accordingly. We also take this opportunity to post a sleep metric changed event for the SDK
// if the sleep totals have changed.
// @param num_sessions the number of sessions in the sessions array
// @param sessions array of activity sessions
// @param now_utc the UTC time when the activity sessions were computed
// @param max_end_utc Only include sleep sessions that end BEFORE this time
// @param last_processed_utc When activity sessions were computed, this is the UTC of the
//        most recent minute we had access to when activities were computed.
static void prv_update_sleep_metrics(time_t now_utc, time_t max_end_utc,
                                     time_t last_processed_utc) {
  ActivityState *state = activity_private_state();
  pbl_mutex_lock(&state->mutex, PBL_FOREVER);
  {
    // We will be filling in this structure based on the sleep sessions
    ActivitySleepData *sleep_data = &state->sleep_data;

    // If we detect a change in the sleep metrics, we want to post a health event
    ActivitySleepData prev_sleep_data = *sleep_data;

    // Collect stats on sleep
    ActivitySleepStats stats;
    if (!prv_compute_sleep_stats(now_utc, 0 /*min_end_utc*/, max_end_utc, &stats)) {
      // No sleep session to be in, e.g. it was lost across a reboot or rejected
      sleep_data->total_minutes = 0;
      sleep_data->restful_minutes = 0;
      sleep_data->enter_at_minute = 0;
      sleep_data->exit_at_minute = 0;
      if (sleep_data->cur_state != ActivitySleepStateAwake) {
        sleep_data->cur_state = ActivitySleepStateAwake;
        sleep_data->cur_state_elapsed_minutes = 0;
      }
      goto post_event;
    }

    // Update our sleep metrics
    sleep_data->total_minutes = stats.total_minutes;
    sleep_data->restful_minutes = stats.restful_minutes;

    // Fill in the enter and exit minute
    uint16_t enter_minute = time_util_get_minute_of_day(stats.enter_utc);
    uint16_t exit_minute = time_util_get_minute_of_day(stats.today_exit_utc);
    sleep_data->enter_at_minute = enter_minute;
    sleep_data->exit_at_minute = exit_minute;

    // Fill in the rest of the sleep data metrics: the current state, and how long we have been
    // in the current state
    uint32_t delta_min = abs((int32_t)(last_processed_utc - stats.last_exit_utc)) / PBL_SEC_PER_MIN;

    // Figure out our current state
    if (delta_min > 1) {
      // We are awake
      sleep_data->cur_state = ActivitySleepStateAwake;
      if (stats.last_exit_utc != 0) {
        sleep_data->cur_state_elapsed_minutes = (now_utc - stats.last_exit_utc) / PBL_SEC_PER_MIN;
      } else {
        sleep_data->cur_state_elapsed_minutes = PBL_MIN_PER_DAY;
      }
    } else {
      // We are still sleeping
      if (stats.last_deep_exit_utc == stats.last_exit_utc) {
        sleep_data->cur_state = ActivitySleepStateRestfulSleep;
      } else {
        sleep_data->cur_state = ActivitySleepStateLightSleep;
      }
      sleep_data->cur_state_elapsed_minutes =
          (stats.last_session_len_sec + now_utc - stats.last_exit_utc) / PBL_SEC_PER_MIN;
    }

  post_event:
    // If the info that is part of a health sleep event has changed, send out a notification event
    if ((sleep_data->total_minutes != prev_sleep_data.total_minutes) ||
        (sleep_data->restful_minutes != prev_sleep_data.restful_minutes)) {
      // Post a sleep changed event
      health_events_notify(&(struct health_event){
        .type = HealthEventSleepUpdate,
        .data.sleep_update = {
          .total_seconds = sleep_data->total_minutes * PBL_SEC_PER_MIN,
          .total_restful_seconds = sleep_data->restful_minutes * PBL_SEC_PER_MIN,
        },
      });
    }

    if (sleep_data->cur_state != prev_sleep_data.cur_state) {
      // Debug logging
      PBL_LOG_DBG("total_min: %" PRIu32 ", deep_min: %" PRIu32 ", state: %" PRIu32
                  ", "
                  "state_min: %" PRIu32 "",
                  sleep_data->total_minutes, sleep_data->restful_minutes, sleep_data->cur_state,
                  sleep_data->cur_state_elapsed_minutes);
    }
  }
  pbl_mutex_unlock(&state->mutex);
}

// --------------------------------------------------------------------------------------------
time_t activity_sessions_prv_get_sleep_window_start_utc(time_t now_utc) {
  time_t start_of_today_utc = time_util_get_midnight_of(now_utc);
  int minute_of_day = time_util_get_minute_of_day(now_utc);
  int last_sleep_second_of_day = ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY * PBL_SEC_PER_MIN;

  if (minute_of_day < ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY) {
    // It is before the ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY (currently 9pm) cutoff, so use
    // the previous day's cutoff
    return start_of_today_utc - (PBL_SEC_PER_DAY - last_sleep_second_of_day);
  } else {
    // It is after 9pm, so use the 9pm cutoff
    return start_of_today_utc + last_sleep_second_of_day;
  }
}

// --------------------------------------------------------------------------------------------
void activity_sessions_prv_get_sleep_bounds_utc(time_t now_utc, time_t *enter_utc,
                                                time_t *exit_utc) {
  time_t first_sleep_utc = activity_sessions_prv_get_sleep_window_start_utc(now_utc);

  // Compute stats for today
  ActivitySleepStats stats;
  prv_compute_sleep_stats(now_utc, first_sleep_utc /*min_utc*/, now_utc /*max_utc*/, &stats);
  *enter_utc = stats.enter_utc;
  *exit_utc = stats.today_exit_utc;
}

// --------------------------------------------------------------------------------------------
// Goes through a list of activity sessions and logs new ones to data logging
static void prv_log_activities(time_t now_utc) {
  ActivityState *state = activity_private_state();
  // Activity classes. All of the activities in a class share the same "_exit_at_utc" state in
  // the globals and the same settings key to persist it.
  enum {
    // for ActivitySessionType_Sleep, ActivitySessionType_Nap
    ActivityClass_Sleep = 0,
    // for ActivitySessionType_RestfulSleep, ActivitySessionType_RestfulNap
    ActivityClass_RestfulSleep = 1,
    // for ActivitySessionType_Walk, ActivitySessionType_Run and the workout types
    ActivityClass_Step = 2,

    // Leave at end
    ActivityClassCount,
  };

  // List of event classes and info on each
  typedef struct {
    ActivitySettingsKey key; // settings key used to store last UTC time for this activity class
    time_t *exit_utc;        // pointer to last UTC time in our globals
    bool modified;           // true if we need to update it.
  } ActivityClassParams;

  ActivityClassParams class_settings[ActivityClassCount] = {
    {ActivitySettingsKeyLastSleepActivityUTC, &state->logged_sleep_activity_exit_at_utc, false},

    {ActivitySettingsKeyLastRestfulSleepActivityUTC,
     &state->logged_restful_sleep_activity_exit_at_utc, false},

    {ActivitySettingsKeyLastStepActivityUTC, &state->logged_step_activity_exit_at_utc, false},
  };

  bool exit_utc_changed = false;

  // A clock set into the future and corrected later leaves future exit times behind, which
  // would mark every new session as already logged. Reset them; the phone dedups re-sent ones.
  for (int i = 0; i < ActivityClassCount; i++) {
    ActivityClassParams *params = &class_settings[i];
    if (*params->exit_utc > now_utc) {
      PBL_LOG_WRN("Last logged activity exit time in the future, resetting");
      *params->exit_utc = 0;
      params->modified = true;
      exit_utc_changed = true;
    }
  }

  ActivitySession *session = state->activity_sessions;
  for (uint32_t i = 0; i < state->activity_sessions_count; i++, session++) {
    // Get info on this activity
    uint32_t session_len_sec = session->length_min * PBL_SEC_PER_MIN;
    time_t session_exit_utc = session->start_utc + session_len_sec;

    // Sessions ending in the future were recorded with a wrong clock, don't log them
    if (session_exit_utc > now_utc) {
      continue;
    }

    ActivityClassParams *params = nullptr;
    switch (session->type) {
      case ActivitySessionType_Sleep:
      case ActivitySessionType_Nap:
        params = &class_settings[ActivityClass_Sleep];
        break;

      case ActivitySessionType_RestfulSleep:
      case ActivitySessionType_RestfulNap:
        params = &class_settings[ActivityClass_RestfulSleep];
        break;

      case ActivitySessionType_Walk:
      case ActivitySessionType_Run:
      case ActivitySessionType_Open:
      case ActivitySessionType_Cycling:
      case ActivitySessionType_Strength:
      case ActivitySessionType_Swimming:
      case ActivitySessionType_Skiing:
      case ActivitySessionType_Pickleball:
      case ActivitySessionType_Tennis:
      case ActivitySessionType_Boxing:
      case ActivitySessionType_Rowing:
        params = &class_settings[ActivityClass_Step];
        break;
      case ActivitySessionType_None:
      case ActivitySessionTypeCount:
        pbl_panic();
        break;
    }
    PBL_ASSERTN(params);

    // If this is an event we already logged, or it's still ongoing, don't log it
    if (session->ongoing || (session_exit_utc <= *params->exit_utc)) {
      continue;
    }

    // Don't log *any* sleep events until we know for sure we are awake. For restful sessions
    // in particular, even if the session ended, it might later be converted to a restful nap
    // session (after the container sleep session it is in finally ends).
    if (activity_sessions_prv_is_sleep_activity(session->type)) {
      if (state->sleep_data.cur_state != ActivitySleepStateAwake) {
        continue;
      }
    }

    // Log this event
    activity_sessions_prv_send_activity_session_to_data_logging(session);
    *params->exit_utc = session_exit_utc;
    params->modified = true;
    exit_utc_changed = true;
  }

  // Update settings file if any exit times changed
  if (exit_utc_changed) {
    pbl_mutex_lock(&state->mutex, PBL_FOREVER);
    struct pbl_settings_file *file = activity_private_settings_open();
    if (file) {
      for (int i = 0; i < ActivityClassCount; i++) {
        ActivityClassParams *params = &class_settings[i];
        int result = activity_private_settings_set_time(file, params->key, *params->exit_utc);
        if (result < 0) {
          PBL_LOG_ERR("Error saving last event time");
        }
      }
      activity_private_settings_close(file);
    }
    pbl_mutex_unlock(&state->mutex);
  }
}

// ------------------------------------------------------------------------------------------------
// ActivitySession as stored on flash, in the layout earlier firmware reads. The start time is
// unsigned 32 bits, widened when loaded.
typedef struct PBL_PACKED {
  uint32_t start_utc;
  uint16_t length_min;
  uint8_t type;
  uint8_t flags;
  ActivitySessionDataStepping step_data;
} ActivitySessionStored;
static_assert(sizeof(ActivitySessionStored) == 16, "ActivitySessionStored is persisted");

typedef ActivitySessionStored ActivitySessionsStored[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];

static int prv_load_stored_sessions(struct pbl_settings_file *file, ActivitySettingsKey key,
                                    time_t utc_now, ActivitySession *sessions, size_t count) {
  const size_t len = sizeof(ActivitySessionStored) * count;
  ActivitySessionStored *stored = pbl_malloc(len);
  if (!stored) {
    return -ENOMEM;
  }
  const int result = pbl_settings_get(file, &key, sizeof(key), stored, len);
  if (result == 0) {
    for (size_t i = 0; i < count; i++) {
      sessions[i] = (ActivitySession){
        .start_utc = activity_private_time_from_stored(stored[i].start_utc, utc_now),
        .length_min = stored[i].length_min,
        .type = stored[i].type,
        .flags = stored[i].flags,
        .step_data = stored[i].step_data,
      };
    }
  }
  pbl_free(stored);
  return result;
}

// ------------------------------------------------------------------------------------------------
int activity_sessions_prv_save(struct pbl_settings_file *file) {
  ActivityState *state = activity_private_state();
  ActivitySettingsKey key = ActivitySettingsKeyStoredActivities;
  ActivitySessionStored *stored = pbl_malloc(sizeof(ActivitySessionsStored));
  if (!stored) {
    return -ENOMEM;
  }
  for (size_t i = 0; i < PBL_ARRAY_SIZE(state->activity_sessions); i++) {
    const ActivitySession *session = &state->activity_sessions[i];
    stored[i] = (ActivitySessionStored){
      .start_utc = (uint32_t)session->start_utc,
      .length_min = session->length_min,
      .type = session->type,
      .flags = session->flags,
      .step_data = session->step_data,
    };
  }
  const int result =
      pbl_settings_set(file, &key, sizeof(key), stored, sizeof(ActivitySessionsStored));
  pbl_free(stored);
  return result;
}

// ------------------------------------------------------------------------------------------------
// Load in the stored activities from our settings file
void activity_sessions_prv_init(struct pbl_settings_file *file, time_t utc_now) {
  ActivityState *state = activity_private_state();
  ActivitySettingsKey key = ActivitySettingsKeyStoredActivities;

  // Check the length first. The pbl_settings_get() call will not return an error if we ask
  // for less than the value size
  int stored_len = pbl_settings_get_len(file, &key, sizeof(key));
  if (stored_len == 0) {
    PBL_LOG_DBG("No stored activity sessions");
    return;
  }
  if (stored_len != sizeof(ActivitySessionsStored)) {
    PBL_LOG_WRN("Stored activities incompatible: len %d != %d", stored_len,
                (int)sizeof(ActivitySessionsStored));
    return;
  }

  // Read in the stored activities
  int result = prv_load_stored_sessions(file, key, utc_now, state->activity_sessions,
                                        PBL_ARRAY_SIZE(state->activity_sessions));
  if (result < 0) {
    return;
  }

  // Scan to see how many valid activities we have.
  ActivitySession *session = state->activity_sessions;
  ActivitySession null_session = {};
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(state->activity_sessions); i++, session++) {
    if (!memcmp(session, &null_session, sizeof(null_session))) {
      // Empty session detected, we are done
      break;
    }
    if (!prv_is_valid_activity_session(session)) {
      // NOTE: We check for full validity as well as we can (rather than just checking for a
      // non-null activity start time for example) because there have been cases where
      // flash got corrupted.
      PBL_LOG_HEXDUMP_INFO((void *)state->activity_sessions, sizeof(state->activity_sessions));
      PBL_LOG_ERR("Invalid activity session detected - could be flash corruption");

      // Remove them from flash so that we don't get into a reboot loop
      pbl_settings_delete(file, &key, sizeof(key));
      pbl_panic();
    }
    state->activity_sessions_count++;
  }

  // Remove any activities that don't belong to "today" or that are ongoing
  activity_sessions_prv_remove_out_of_range_activity_sessions(utc_now, true /*remove_ongoing*/);

  PBL_LOG_INFO("Restored %" PRIu16 " activities from storage", state->activity_sessions_count);
}

// --------------------------------------------------------------------------------------
void PBL_NOINLINE activity_sessions_prv_minute_handler(time_t utc_sec) {
  ActivityState *state = activity_private_state();
  time_t last_sleep_processed_utc = activity_algorithm_get_last_sleep_utc();

  // Post process sleep sessions if we got any new sleep sessions that showed up
  if (state->sleep_sessions_modified) {
    // Post-process the sleep activities. This is where we relabel sleep sessions as nap
    // sessions, depending on time and length heuristics.
    activity_algorithm_post_process_sleep_sessions(state->activity_sessions_count,
                                                   state->activity_sessions);
    state->sleep_sessions_modified = false;
  }

  // Update sleep metrics
  // For today's metrics, we include sleep sessions that end between
  // ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY the previous day and ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY
  // today. activity_algorithm_get_activity_sessions() insures that we only get sessions
  // that end after ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY the previous day, so we just need to insure
  // that the end BEFORE ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY today.
  int last_sleep_utc_of_day =
      time_util_get_midnight_of(utc_sec) + ACTIVITY_LAST_SLEEP_MINUTE_OF_DAY * PBL_SEC_PER_MIN;
  prv_update_sleep_metrics(utc_sec, last_sleep_utc_of_day, last_sleep_processed_utc);

  // Log any new activities we detected to the phone
  prv_log_activities(utc_sec);
}

// ------------------------------------------------------------------------------------------------
bool activity_sessions_is_session_type_ongoing(ActivitySessionType type) {
  ActivityState *state = activity_private_state();
  bool rv = false;

  pbl_mutex_lock(&state->mutex, PBL_FOREVER);
  {
    for (int i = 0; i < state->activity_sessions_count; i++) {
      const ActivitySession *session = &state->activity_sessions[i];
      if (session->type == type && session->ongoing) {
        rv = true;
        break;
      }
    }
  }
  pbl_mutex_unlock(&state->mutex);
  return rv;
}

// ------------------------------------------------------------------------------------------------
PBL_SYSCALL(bool, sys_activity_sessions_is_session_type_ongoing, (VAL, ActivitySessionType, type)) {
  if (from_user && !health_permission_allowed(pebble_task_get_current())) {
    return false;
  }
  return activity_sessions_is_session_type_ongoing(type);
}
