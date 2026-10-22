/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stddef.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/accel.h>
#include <pbl/drivers/vibe.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/services/accel_manager.h>
#include <pbl/services/time.h>
#include <pbl/services/vibe_pattern.h>
#include <pbl/util/list.h>
#include <pbl/util/math.h>

#include <kernel/events.h>
#include <kernel/pebble_tasks.h>
#include <syscall/syscall.h>

PBL_LOG_MODULE_DEFINE(service_vibe_pattern, CONFIG_SERVICE_VIBE_PATTERN_LOG_LEVEL);

typedef struct {
  ListNode list_node;
  uint64_t time_start;
  uint64_t time_end;
} VibeHistory;

// The maximum history we need to keep is based on the maximum time between accel samples (the
// lowest sampling rate) in milliseconds and the maximum number of accel samples per update.
#define MAX_HISTORY_MS (pbl_accel_get_max_num_samples(ACCEL) * 1000 / ACCEL_MINIMUM_SAMPLING_RATE)
#define END_NOT_SET    0
#define HISTORY_CLEAR_ALL 0

static PBL_MUTEX_DEFINE(s_vibe_history_mutex);
static VibeHistory *s_vibe_history = nullptr;
static bool s_vibe_history_enabled = false;
static bool s_vibe_service_enabled = true;
//! Keep the motor driver powered between patterns, for prompt vibes. When false, it is powered
//! down once a pattern ends and back up by the next one.
static bool s_vibe_keep_powered = true;

PBL_SYSCALL(bool, sys_vibe_history_was_vibrating, (VAL, uint64_t, time_search)) {
  bool rc = false;

  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  VibeHistory *node = s_vibe_history;
  while (node) {
    if (node->time_end == END_NOT_SET && time_search >= node->time_start) {
      rc = true;
      break;
    }
    if (time_search >= node->time_start && time_search <= node->time_end) {
      rc = true;
      break;
    }
    node = (VibeHistory *)list_get_next((ListNode *)node);
  }
  pbl_mutex_unlock(&s_vibe_history_mutex);
  return rc;
}

// @param cutoff The time to cut off the list at. 0 means to clear the list.
static void prv_vibe_history_clear(uint64_t cutoff) {
  pbl_mutex_assert_held(&s_vibe_history_mutex, true);
  while (s_vibe_history &&
         (cutoff == HISTORY_CLEAR_ALL || s_vibe_history->time_end != END_NOT_SET)) {
    VibeHistory *vibe = s_vibe_history;
    if (cutoff != HISTORY_CLEAR_ALL && vibe->time_end >= cutoff) {
      break;
    }
    s_vibe_history = (VibeHistory *)list_get_next((ListNode *)vibe);
    pbl_free(vibe);
  }
}

PBL_SYSCALL(void, sys_vibe_history_start_collecting) {
  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  s_vibe_history_enabled = true;
  pbl_mutex_unlock(&s_vibe_history_mutex);
}

PBL_SYSCALL(void, sys_vibe_history_stop_collecting) {
  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  s_vibe_history_enabled = false;
  prv_vibe_history_clear(HISTORY_CLEAR_ALL);
  pbl_mutex_unlock(&s_vibe_history_mutex);
}

static void prv_vibe_history_start_event(void) {
  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  if (!s_vibe_history_enabled) {
    pbl_mutex_unlock(&s_vibe_history_mutex);
    return;
  }
  VibeHistory *vibe = pbl_malloc(sizeof(VibeHistory));
  if (vibe == nullptr) {
    s_vibe_history_enabled = false;
    pbl_mutex_unlock(&s_vibe_history_mutex);
    return;
  }
  list_init((ListNode *)vibe);
  vibe->time_start = pbl_realtime_ms();
  vibe->time_end = END_NOT_SET;

  if (s_vibe_history == nullptr) {
    s_vibe_history = vibe;
  } else {
    list_append((ListNode *)s_vibe_history, (ListNode *)vibe);
  }
  prv_vibe_history_clear(vibe->time_start - MAX_HISTORY_MS);
  pbl_mutex_unlock(&s_vibe_history_mutex);
}

// Ends the last vibration event
static void prv_vibe_history_end_event(void) {
  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  if (!s_vibe_history_enabled || !s_vibe_history) {
    // Possible that it was enabled while the watch was vibrating.
    pbl_mutex_unlock(&s_vibe_history_mutex);
    return;
  }

  uint64_t now_ms = pbl_realtime_ms();

  VibeHistory *vibe = (VibeHistory *)list_get_tail((ListNode *)s_vibe_history);
  if (vibe->time_end == END_NOT_SET) {
    vibe->time_end = now_ms;
  }
  pbl_mutex_unlock(&s_vibe_history_mutex);
}

typedef struct {
  ListNode list_node;
  uint32_t duration_ms;
  int32_t strength;
} VibePatternStep;

static const uint32_t MAX_VIBE_DURATION_MS = 10000;

static void prv_timer_callback(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_pattern_timer, prv_timer_callback);
static bool s_pattern_in_progress = false;
// Source that started the active pattern; VibePatternOwner_Other when none is live.
static VibePatternOwner s_pattern_owner = VibePatternOwner_Other;
// Owner to assign to the next started pattern, set by vibe_pattern_set_owner();
// consumed (reset to _Other) when the pattern starts.
static VibePatternOwner s_pending_owner = VibePatternOwner_Other;
// Reference points for drift-free step scheduling. The pattern's t=0 is anchored
// to s_pattern_start_ticks; s_pattern_deadline_ms is the (start-relative)
// completion time of the step the timer is currently waiting on. Each step's
// timeout is computed against an absolute deadline so per-callback scheduling
// jitter does not accumulate across long patterns (the Reveille score, for
// example, expands to ~180 chained steps).
static uint64_t s_pattern_start_ticks = 0;
static uint64_t s_pattern_deadline_ms = 0;
// s_vibe_strength is the current vibration strength setting of the motor
static int32_t s_vibe_strength = VIBE_STRENGTH_OFF;
// Tick at which the motor was last active (turned on or last transitioned off).
// Used to suppress vibration-induced false shake/tap detections. 0 = never.
static uint64_t s_last_vibe_active_tick = 0;
// s_vibe_strength_default is the vibrations strength of the motor used when one is not specified
// explicitly, and can be changed in the notification vibration strength setting.
static int32_t s_vibe_strength_default = VIBE_STRENGTH_MAX;

static PBL_MUTEX_DEFINE(s_vibe_pattern_mutex);
static VibePatternStep *s_vibe_queue_head = nullptr;

//! Analytics: Track time-weighted average strength
static uint64_t s_strength_time_product_sum;  // Sum of (strength_pct × time_ms)
static uint64_t s_last_strength_sample_ticks; // Timestamp of last sample
static uint8_t s_last_sampled_strength_pct;   // Last strength percentage sampled
static uint32_t s_total_vibe_on_time_ms;      // Total vibe on time tracked internally

void vibes_init() {
  s_pattern_in_progress = false;

  // Initialize strength analytics tracking
  s_strength_time_product_sum = 0;
  s_last_strength_sample_ticks = 0;
  s_last_sampled_strength_pct = 0;
  s_total_vibe_on_time_ms = 0;
}

static void prv_update_strength_analytics(uint8_t new_strength_pct) {
  uint64_t now_ticks = pbl_uptime_ticks();

  // Calculate time delta in ms since last sample
  if (s_last_strength_sample_ticks > 0) {
    uint32_t time_delta_ms = ((now_ticks - s_last_strength_sample_ticks) * 1000) / PBL_TICK_HZ;

    // Accumulate strength × time for weighted average calculation
    // Use last sampled strength for the period that just elapsed
    s_strength_time_product_sum += (uint64_t)s_last_sampled_strength_pct * time_delta_ms;

    // Track total on-time when strength is above zero
    if (s_last_sampled_strength_pct > 0) {
      s_total_vibe_on_time_ms += time_delta_ms;
    }
  }

  // Update tracking variables
  s_last_strength_sample_ticks = now_ticks;
  s_last_sampled_strength_pct = new_strength_pct;
}

//! Turn the vibe motor on or off.
//!
//! This function should be used instead of pbl_vibe_start() so that the vibe
//! history is kept in sync with the vibe state.
//! The caller must be holding s_vibe_pattern_mutex
static void prv_vibes_set_vibe_strength(int32_t new_strength) {
  pbl_mutex_assert_held(&s_vibe_pattern_mutex, true);
  if (!s_vibe_service_enabled) {
    PBL_ASSERTN(s_vibe_strength == VIBE_STRENGTH_OFF);
    return;
  }

  // Track strength for analytics (convert to percentage: -100..100 -> 0..100%)
  // Take absolute value since we care about vibration intensity, not direction
  uint8_t new_strength_pct = (PBL_ABS(new_strength) * 100) / VIBE_STRENGTH_MAX;
  prv_update_strength_analytics(new_strength_pct);

  if (new_strength != VIBE_STRENGTH_OFF) {
    (void)pbl_vibe_start(VIBE, new_strength);
    s_last_vibe_active_tick = pbl_uptime_ticks();
    if (s_vibe_strength == VIBE_STRENGTH_OFF) {
      // Transitioning from off to on
      PBL_ANALYTICS_TIMER_START(vibrator_on_time_ms);
      prv_vibe_history_start_event();
    }
  } else {
    (void)pbl_vibe_stop(VIBE);
    if (s_vibe_strength != VIBE_STRENGTH_OFF) {
      // Transitioning from on to off; stamp the end so the shake holdoff runs
      // from when the motor actually stopped.
      s_last_vibe_active_tick = pbl_uptime_ticks();
      PBL_ANALYTICS_TIMER_STOP(vibrator_on_time_ms);
      prv_vibe_history_end_event();
    }
  }
  s_vibe_strength = new_strength;
}

//! Power the motor driver down if nothing will drive it until the next pattern.
//! The caller must be holding s_vibe_pattern_mutex
static void prv_suspend_if_idle(void) {
  pbl_mutex_assert_held(&s_vibe_pattern_mutex, true);
  if ((s_vibe_service_enabled && s_vibe_keep_powered) || s_pattern_in_progress ||
      (s_vibe_strength != VIBE_STRENGTH_OFF)) {
    return;
  }
  (void)pbl_vibe_suspend(VIBE);
}

void vibe_service_set_enabled(bool enable) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  if (enable != s_vibe_service_enabled) {
    // ensure that the vibe is off before disabling it. No op if enabling it
    prv_vibes_set_vibe_strength(VIBE_STRENGTH_OFF);
    s_vibe_service_enabled = enable;
  }
  prv_suspend_if_idle();
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

void vibe_service_set_keep_powered(bool keep_powered) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  s_vibe_keep_powered = keep_powered;
  prv_suspend_if_idle();
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

//! Extend the pattern's absolute deadline by step_duration_ms and return the
//! timer duration to schedule for the next step, compensating for any
//! callback-scheduling latency that has elapsed since the pattern started.
//! Caller must hold s_vibe_pattern_mutex.
static uint32_t prv_next_timeout_ms(uint32_t step_duration_ms) {
  s_pattern_deadline_ms += step_duration_ms;
  const uint64_t elapsed_ticks = pbl_uptime_ticks() - s_pattern_start_ticks;
  const uint64_t elapsed_ms = (elapsed_ticks * 1000) / PBL_TICK_HZ;
  if (s_pattern_deadline_ms <= elapsed_ms) {
    // Already late — fire as soon as the timer service can. The deadline
    // accumulator preserves the planned schedule so subsequent steps still
    // line up against the original anchor.
    return 1;
  }
  return (uint32_t)(s_pattern_deadline_ms - elapsed_ms);
}

static void prv_timer_callback(struct pbl_work *work) {
  if (s_vibe_queue_head == nullptr) {
    PBL_LOG_ERR("Tried to handle a vibe event with a null vibe queue");
    return;
  }

  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  // remove the event I've finished
  VibePatternStep *removed_node = s_vibe_queue_head;
  s_vibe_queue_head = (VibePatternStep *)list_pop_head((ListNode *)s_vibe_queue_head);
  pbl_free(removed_node);

  if (s_vibe_queue_head != nullptr) {
    // move to the next step
    prv_vibes_set_vibe_strength(s_vibe_queue_head->strength);
    const uint32_t next_ms = prv_next_timeout_ms(s_vibe_queue_head->duration_ms);
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_pattern_timer, PBL_MSEC(next_ms));
  } else {
    // I'm done with the active pattern
    // make sure it's off
    prv_vibes_set_vibe_strength(VIBE_STRENGTH_OFF);
    s_pattern_in_progress = false;
    s_pattern_owner = VibePatternOwner_Other;
    PBL_LOG_DBG("vibe_pattern: pattern complete");
    prv_suspend_if_idle();
  }

  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

int32_t vibes_get_vibe_strength(void) {
  return s_vibe_strength;
}

int32_t vibes_get_default_vibe_strength(void) {
  return s_vibe_strength_default;
}

void vibes_set_default_vibe_strength(int32_t vibe_strength_default) {
  s_vibe_strength_default = vibe_strength_default;
}

PBL_SYSCALL(int32_t, sys_vibe_get_vibe_strength) {
  return vibes_get_vibe_strength();
}

uint32_t vibes_get_time_since_last_vibe_ms(void) {
  if (s_last_vibe_active_tick == 0) {
    // Motor has never run this boot.
    return UINT32_MAX;
  }
  uint64_t elapsed = pbl_uptime_ticks() - s_last_vibe_active_tick;
  uint64_t elapsed_ms = (uint64_t)elapsed * 1000 / PBL_TICK_HZ;
  return (elapsed_ms > UINT32_MAX) ? UINT32_MAX : (uint32_t)elapsed_ms;
}

bool prv_vibe_pattern_enqueue_step_raw(uint32_t duration_ms, int32_t strength) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  if (s_pattern_in_progress ||
      list_count((ListNode *)s_vibe_queue_head) >= CONFIG_SERVICE_VIBE_PATTERN_MAX_STEPS) {
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return false;
  }

  VibePatternStep *step = pbl_malloc(sizeof(VibePatternStep));
  if (step == nullptr) {
    PBL_LOG_ERR("Couldn't malloc for a vibe step");
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return false;
  }

  list_init((ListNode *)step);
  step->duration_ms = PBL_MIN(duration_ms, MAX_VIBE_DURATION_MS);
  step->strength = PBL_CLAMP(strength, VIBE_STRENGTH_MIN, VIBE_STRENGTH_MAX);

  if (s_vibe_queue_head == nullptr) {
    // Fresh queue: take the explicitly-set owner, else default by task.
    if (s_pending_owner != VibePatternOwner_Other) {
      s_pattern_owner = s_pending_owner;
    } else {
      switch (pebble_task_get_current()) {
        case PebbleTask_App:
          s_pattern_owner = VibePatternOwner_App;
          break;
        case PebbleTask_Worker:
          s_pattern_owner = VibePatternOwner_Worker;
          break;
        default:
          s_pattern_owner = VibePatternOwner_Other;
          break;
      }
    }
    s_pending_owner = VibePatternOwner_Other;
    s_vibe_queue_head = step;
  } else {
    list_append((ListNode *)s_vibe_queue_head, (ListNode *)step);
  }

  pbl_mutex_unlock(&s_vibe_pattern_mutex);

  return true;
}

PBL_SYSCALL(bool, sys_vibe_pattern_enqueue_step_raw, (VAL, uint32_t, duration_ms),
            (VAL, int32_t, strength)) {
  return prv_vibe_pattern_enqueue_step_raw(duration_ms, strength);
}

PBL_SYSCALL(bool, sys_vibe_pattern_enqueue_step, (VAL, uint32_t, duration_ms), (VAL, bool, on)) {
  return prv_vibe_pattern_enqueue_step_raw(duration_ms,
                                           on ? s_vibe_strength_default : VIBE_STRENGTH_OFF);
}

PBL_SYSCALL(void, sys_vibe_pattern_trigger_start) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  if (s_vibe_queue_head == nullptr || s_pattern_in_progress) {
    // either no vibes queued or I've already started
    PBL_LOG_DBG("vibe_pattern: start ignored, queued=%d, in_progress=%d, enabled=%d",
                s_vibe_queue_head != nullptr, s_pattern_in_progress, s_vibe_service_enabled);
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return;
  }

#if !defined(CONFIG_RECOVERY_FW)
  if (PBL_SHOULD_LOG(LOG_LEVEL_DEBUG)) {
    unsigned int step_count = 0;
    uint32_t total_duration_ms = 0;
    VibePatternStep *step = s_vibe_queue_head;
    while (step) {
      step_count++;
      total_duration_ms += step->duration_ms;
      step = (VibePatternStep *)list_get_next((ListNode *)step);
    }
    PBL_LOG_DBG("vibe_pattern: trigger_start, %u steps, %" PRIu32 "ms total, strength=%" PRId32
                ", enabled=%d",
                step_count, total_duration_ms, s_vibe_queue_head->strength, s_vibe_service_enabled);
  }
#endif

  s_pattern_start_ticks = pbl_uptime_ticks();
  s_pattern_deadline_ms = 0;
  prv_vibes_set_vibe_strength(s_vibe_queue_head->strength);
  s_pattern_in_progress = true;
  const uint32_t first_ms = prv_next_timeout_ms(s_vibe_queue_head->duration_ms);
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_pattern_timer, PBL_MSEC(first_ms));
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

// Stop the active pattern and drop queued steps. Caller holds s_vibe_pattern_mutex.
static void prv_clear_pattern_locked(void) {
  pbl_mutex_assert_held(&s_vibe_pattern_mutex, true);
  pbl_delayed_work_cancel(&s_pattern_timer);
  unsigned int dropped_steps = 0;
  while (s_vibe_queue_head) {
    VibePatternStep *removed_node = s_vibe_queue_head;
    s_vibe_queue_head = (VibePatternStep *)list_pop_head((ListNode *)s_vibe_queue_head);
    pbl_free(removed_node);
    dropped_steps++;
  }
  // Log whether a pattern was still live and whether the motor was on: a
  // clear that finds the motor on with no active pattern is a wedged vibe.
  PBL_LOG_DBG("vibe_pattern: clear, in_progress=%d, strength=%" PRId32 ", %u steps dropped",
              s_pattern_in_progress, s_vibe_strength, dropped_steps);
  prv_vibes_set_vibe_strength(VIBE_STRENGTH_OFF);
  s_pattern_in_progress = false;
  s_pattern_owner = VibePatternOwner_Other;
  prv_suspend_if_idle();
}

PBL_SYSCALL(void, sys_vibe_pattern_clear) {
  if (from_user) {
    vibe_pattern_clear_for_owner((pebble_task_get_current() == PebbleTask_Worker)
                                     ? VibePatternOwner_Worker
                                     : VibePatternOwner_App);
    return;
  }

  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  prv_clear_pattern_locked();
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

void vibe_pattern_set_owner(VibePatternOwner owner) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  s_pending_owner = owner;
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

// Clear the active pattern only if `owner` started it; no-op otherwise.
void vibe_pattern_clear_for_owner(VibePatternOwner owner) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  if (s_pattern_owner == owner) {
    prv_clear_pattern_locked();
  }
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

static void prv_collect_vibe_stats(void) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  // Capture one final sample to account for time since last strength change
  uint8_t current_strength_pct = (PBL_ABS(s_vibe_strength) * 100) / VIBE_STRENGTH_MAX;
  prv_update_strength_analytics(current_strength_pct);

  // Calculate time-weighted average strength using internally tracked on-time
  uint32_t avg_strength_pct = 0;
  if (s_total_vibe_on_time_ms > 0) {
    // Calculate weighted average: sum(strength × time) / total_time
    avg_strength_pct = s_strength_time_product_sum / s_total_vibe_on_time_ms;
  }

  PBL_ANALYTICS_SET_UNSIGNED(vibrator_avg_strength_pct, avg_strength_pct);

  // Reset accumulators for next period
  s_strength_time_product_sum = 0;
  s_total_vibe_on_time_ms = 0;
  s_last_strength_sample_ticks = pbl_uptime_ticks();

  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_vibe_stats);
