/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stddef.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/haptics.h>
#include <pbl/drivers/sensor.h>
#include <pbl/haptics/player.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/list.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/time.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DEFINE(service_vibe_pattern, CONFIG_SERVICE_VIBE_PATTERN_LOG_LEVEL);

typedef struct {
  ListNode list_node;
  uint64_t time_start;
  uint64_t time_end;
} VibeHistory;

#define END_NOT_SET       0
#define HISTORY_CLEAR_ALL 0

// The maximum history we need to keep is based on the maximum time between accel samples (the
// lowest sampling rate) in milliseconds and the maximum number of accel samples per update.
// Takes the accelerometer lock, so it must not be called with the history mutex held.
static uint32_t prv_max_history_ms(void) {
#ifdef CONFIG_SENSOR_ACCEL
  int32_t val = 0;

  (void)pbl_sensor_attr_get(ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), PBL_SENSOR_ATTR_BATCH_MAX,
                            &val);

  return (uint32_t)val * 1000 / ACCEL_MINIMUM_SAMPLING_RATE;
#else
  return 0U;
#endif
}

static PBL_MUTEX_DEFINE(s_vibe_history_mutex);
static VibeHistory *s_vibe_history = nullptr;
static bool s_vibe_history_enabled = false;
static bool s_vibe_service_enabled = true;

bool vibe_history_was_vibrating(uint64_t time_search) {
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

void vibe_history_start_collecting(void) {
  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  s_vibe_history_enabled = true;
  pbl_mutex_unlock(&s_vibe_history_mutex);
}

void vibe_history_stop_collecting(void) {
  pbl_mutex_lock(&s_vibe_history_mutex, PBL_FOREVER);
  s_vibe_history_enabled = false;
  prv_vibe_history_clear(HISTORY_CLEAR_ALL);
  pbl_mutex_unlock(&s_vibe_history_mutex);
}

static void prv_vibe_history_start_event(void) {
  const uint32_t max_history_ms = prv_max_history_ms();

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
  prv_vibe_history_clear(vibe->time_start - max_history_ms);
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

static const uint32_t MAX_VIBE_DURATION_MS = 10000;

//! Steps the queue grows by.
#define STEPS_CHUNK 16U

#ifdef CONFIG_HAPTICS
static void prv_player_amplitude(struct pbl_haptics_player *player, uint8_t amplitude);
static void prv_player_done(struct pbl_haptics_player *player);

static const struct pbl_haptics_player_listener s_player_listener = {
  .amplitude = prv_player_amplitude,
  .done = prv_player_done,
};
static struct pbl_haptics_player s_player;
#endif

// Pattern being queued, then played. The player uses it while s_pattern_in_progress.
static struct pbl_haptics_step *s_steps = nullptr;
static size_t s_num_steps = 0;
static size_t s_steps_capacity = 0;
static bool s_pattern_in_progress = false;
// A pattern is being stopped, with s_vibe_pattern_mutex released: nothing can be queued.
static bool s_pattern_clearing = false;
// The pattern in progress is a hold, which the next hold of its owner takes over
static bool s_pattern_is_hold = false;
// Source that started the active pattern; VibePatternOwner_Other when none is live.
static VibePatternOwner s_pattern_owner = VibePatternOwner_Other;
// Owner to assign to the next started pattern, set by vibe_pattern_set_owner();
// consumed (reset to _Other) when the pattern starts.
static VibePatternOwner s_pending_owner = VibePatternOwner_Other;
// s_vibe_strength is the current vibration strength of the motor
static int32_t s_vibe_strength = VIBE_STRENGTH_OFF;
// Tick at which the motor was last active (turned on or last transitioned off).
// Used to suppress vibration-induced false shake/tap detections. 0 = never.
static uint64_t s_last_vibe_active_tick = 0;
// s_vibe_strength_default is the vibrations strength of the motor used when one is not specified
// explicitly, and can be changed in the notification vibration strength setting.
static int32_t s_vibe_strength_default = VIBE_STRENGTH_MAX;

static PBL_MUTEX_DEFINE(s_vibe_pattern_mutex);

//! Analytics: Track time-weighted average strength
static uint64_t s_strength_time_product_sum;  // Sum of (strength_pct × time_ms)
static uint64_t s_last_strength_sample_ticks; // Timestamp of last sample
static uint8_t s_last_sampled_strength_pct;   // Last strength percentage sampled
static uint32_t s_total_vibe_on_time_ms;      // Total vibe on time tracked internally

void vibes_init() {
  s_pattern_in_progress = false;

#ifdef CONFIG_HAPTICS
  pbl_haptics_player_init(&s_player, HAPTICS, &s_player_listener);
#endif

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

//! Keep the vibe history, the analytics and the current strength in sync with the motor.
//! The caller must be holding s_vibe_pattern_mutex
static void prv_track_vibe_strength(int32_t new_strength) {
  pbl_mutex_assert_held(&s_vibe_pattern_mutex, true);

  prv_update_strength_analytics((new_strength * 100) / VIBE_STRENGTH_MAX);

  if (new_strength != VIBE_STRENGTH_OFF) {
    s_last_vibe_active_tick = pbl_uptime_ticks();
    if (s_vibe_strength == VIBE_STRENGTH_OFF) {
      // Transitioning from off to on
      PBL_ANALYTICS_TIMER_START(vibrator_on_time_ms);
      prv_vibe_history_start_event();
    }
  } else if (s_vibe_strength != VIBE_STRENGTH_OFF) {
    // Transitioning from on to off; stamp the end so the shake holdoff runs
    // from when the motor actually stopped.
    s_last_vibe_active_tick = pbl_uptime_ticks();
    PBL_ANALYTICS_TIMER_STOP(vibrator_on_time_ms);
    prv_vibe_history_end_event();
  }
  s_vibe_strength = new_strength;
}

//! Drop the queued or finished pattern. Caller holds s_vibe_pattern_mutex.
static void prv_free_pattern_locked(void) {
  pbl_free(s_steps);
  s_steps = nullptr;
  s_num_steps = 0;
  s_steps_capacity = 0;
  s_pattern_in_progress = false;
  s_pattern_is_hold = false;
  s_pattern_owner = VibePatternOwner_Other;
}

#ifdef CONFIG_HAPTICS
static void prv_player_amplitude(struct pbl_haptics_player *player, uint8_t amplitude) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  prv_track_vibe_strength(amplitude);
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

static void prv_player_done(struct pbl_haptics_player *player) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  // A clear owns the pattern from the moment it starts
  if (!s_pattern_clearing) {
    prv_free_pattern_locked();
    PBL_LOG_DBG("vibe_pattern: pattern complete");
  }
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}
#endif

int32_t vibes_get_vibe_strength(void) {
  return s_vibe_strength;
}

void vibes_set_default_vibe_strength(int32_t vibe_strength_default) {
  s_vibe_strength_default = PBL_CLAMP(vibe_strength_default, VIBE_STRENGTH_OFF, VIBE_STRENGTH_MAX);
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

static bool prv_enqueue_step(const struct pbl_haptics_step *step) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  if (s_pattern_in_progress || s_pattern_clearing ||
      s_num_steps >= CONFIG_SERVICE_VIBE_PATTERN_MAX_STEPS) {
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return false;
  }

  if (s_num_steps == s_steps_capacity) {
    struct pbl_haptics_step *steps =
        pbl_realloc(s_steps, (s_steps_capacity + STEPS_CHUNK) * sizeof(*steps));
    if (steps == nullptr) {
      PBL_LOG_ERR("Couldn't malloc for a vibe step");
      pbl_mutex_unlock(&s_vibe_pattern_mutex);
      return false;
    }
    s_steps = steps;
    s_steps_capacity += STEPS_CHUNK;
  }

  if (s_num_steps == 0) {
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
  }

  s_steps[s_num_steps++] = *step;

  pbl_mutex_unlock(&s_vibe_pattern_mutex);

  return true;
}

bool vibe_pattern_enqueue_step_raw(uint32_t duration_ms, int32_t strength) {
  const uint16_t step_ms = PBL_MIN(duration_ms, MAX_VIBE_DURATION_MS);

  if (strength <= VIBE_STRENGTH_OFF) {
    return prv_enqueue_step(&(struct pbl_haptics_step)PBL_HAPTICS_STEP_PAUSE(step_ms));
  }

  return prv_enqueue_step(
      &(struct pbl_haptics_step)PBL_HAPTICS_STEP_ON(PBL_MIN(strength, VIBE_STRENGTH_MAX), step_ms));
}

bool vibe_pattern_enqueue_step(uint32_t duration_ms, bool on) {
  return vibe_pattern_enqueue_step_raw(duration_ms,
                                       on ? s_vibe_strength_default : VIBE_STRENGTH_OFF);
}

bool vibe_pattern_enqueue_step_scaled(uint32_t duration_ms, uint8_t scale) {
  return vibe_pattern_enqueue_step_raw(duration_ms,
                                       s_vibe_strength_default * PBL_MIN(scale, 100) / 100);
}

bool vibe_pattern_enqueue_effect(VibeEffect effect, uint8_t scale) {
  static const uint8_t s_primitives[] = {
    [VibeEffect_Tick] = PBL_HAPTICS_PRIMITIVE_TICK,
    [VibeEffect_Click] = PBL_HAPTICS_PRIMITIVE_CLICK,
    [VibeEffect_Thud] = PBL_HAPTICS_PRIMITIVE_THUD,
  };

  const int32_t strength = s_vibe_strength_default * PBL_MIN(scale, 100) / 100;

  if ((unsigned int)effect >= PBL_ARRAY_SIZE(s_primitives)) {
    return false;
  }

  if (strength == VIBE_STRENGTH_OFF) {
    return prv_enqueue_step(&(struct pbl_haptics_step)PBL_HAPTICS_STEP_PAUSE(0));
  }

  return prv_enqueue_step(
      &(struct pbl_haptics_step)PBL_HAPTICS_STEP_PRIMITIVE(s_primitives[effect], strength));
}

void vibe_pattern_hold(uint32_t duration_ms, uint8_t scale) {
  static struct pbl_haptics_step s_hold_steps[2];
  static unsigned int s_hold_next;
  const int32_t strength = s_vibe_strength_default * PBL_MIN(scale, 100) / 100;
  VibePatternOwner owner = VibePatternOwner_Other;
  struct pbl_haptics_step *step;

  if (pebble_task_get_current() == PebbleTask_App) {
    owner = VibePatternOwner_App;
  } else if (pebble_task_get_current() == PebbleTask_Worker) {
    owner = VibePatternOwner_Worker;
  }

  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  if (!s_vibe_service_enabled || s_pattern_clearing || s_num_steps != 0 ||
      (s_pattern_in_progress && (!s_pattern_is_hold || s_pattern_owner != owner))) {
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return;
  }

#ifdef CONFIG_HAPTICS
  // The player may still be reading the step of the last call
  step = &s_hold_steps[s_hold_next++ % PBL_ARRAY_SIZE(s_hold_steps)];
  if (strength == VIBE_STRENGTH_OFF) {
    *step = (struct pbl_haptics_step)PBL_HAPTICS_STEP_PAUSE(0);
  } else {
    *step = (struct pbl_haptics_step)PBL_HAPTICS_STEP_ON(
        strength, PBL_MIN(duration_ms, MAX_VIBE_DURATION_MS));
  }

  if (pbl_haptics_player_play(&s_player, step, 1) == 0) {
    s_pattern_in_progress = true;
    s_pattern_is_hold = true;
    s_pattern_owner = owner;
  }
#endif

  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

void vibe_pattern_trigger_start(void) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  if (s_num_steps == 0 || s_pattern_in_progress || s_pattern_clearing) {
    // either no vibes queued or I've already started
    PBL_LOG_DBG("vibe_pattern: start ignored, queued=%d, in_progress=%d, enabled=%d",
                s_num_steps != 0, s_pattern_in_progress, s_vibe_service_enabled);
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return;
  }

  PBL_LOG_DBG("vibe_pattern: trigger_start, %u steps, enabled=%d", (unsigned int)s_num_steps,
              s_vibe_service_enabled);

#ifdef CONFIG_HAPTICS
  if (s_vibe_service_enabled && pbl_haptics_player_play(&s_player, s_steps, s_num_steps) == 0) {
    s_pattern_in_progress = true;
    s_pattern_is_hold = false;
  }
#endif
  if (!s_pattern_in_progress) {
    prv_free_pattern_locked();
  }

  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

// Stop the active pattern and drop queued steps, of @p owner only unless it is nullptr.
static void prv_clear_pattern(const VibePatternOwner *owner) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  if (s_pattern_clearing || (owner != nullptr && s_pattern_owner != *owner)) {
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
    return;
  }

  // Log whether a pattern was still live and whether the motor was on: a
  // clear that finds the motor on with no active pattern is a wedged vibe.
  PBL_LOG_DBG("vibe_pattern: clear, in_progress=%d, strength=%" PRId32 ", %u steps dropped",
              s_pattern_in_progress, s_vibe_strength, (unsigned int)s_num_steps);

  if (s_pattern_in_progress) {
    // The player's callbacks take the mutex, and stopping waits for them
    s_pattern_clearing = true;
    pbl_mutex_unlock(&s_vibe_pattern_mutex);
#ifdef CONFIG_HAPTICS
    pbl_haptics_player_stop(&s_player);
#endif
    pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
    s_pattern_clearing = false;
    prv_track_vibe_strength(VIBE_STRENGTH_OFF);
  }

  prv_free_pattern_locked();

  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

void vibe_service_set_enabled(bool enable) {
  if (!enable) {
    // ensure that the vibe is off before disabling it
    prv_clear_pattern(nullptr);
  }

  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  s_vibe_service_enabled = enable;
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

void vibe_pattern_clear(void) {
  prv_clear_pattern(nullptr);
}

void vibe_pattern_set_owner(VibePatternOwner owner) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);
  s_pending_owner = owner;
  pbl_mutex_unlock(&s_vibe_pattern_mutex);
}

// Clear the active pattern only if `owner` started it; no-op otherwise.
void vibe_pattern_clear_for_owner(VibePatternOwner owner) {
  prv_clear_pattern(&owner);
}

static void prv_collect_vibe_stats(void) {
  pbl_mutex_lock(&s_vibe_pattern_mutex, PBL_FOREVER);

  // Capture one final sample to account for time since last strength change
  uint8_t current_strength_pct = (s_vibe_strength * 100) / VIBE_STRENGTH_MAX;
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

PBL_SYSCALL(bool, sys_vibe_history_was_vibrating, (VAL, uint64_t, time_search)) {
  return vibe_history_was_vibrating(time_search);
}

PBL_SYSCALL(void, sys_vibe_history_start_collecting) {
  vibe_history_start_collecting();
}

PBL_SYSCALL(void, sys_vibe_history_stop_collecting) {
  vibe_history_stop_collecting();
}

PBL_SYSCALL(int32_t, sys_vibe_get_vibe_strength) {
  return vibes_get_vibe_strength();
}

PBL_SYSCALL(bool, sys_vibe_pattern_enqueue_step_raw, (VAL, uint32_t, duration_ms),
            (VAL, int32_t, strength)) {
  return vibe_pattern_enqueue_step_raw(duration_ms, strength);
}

PBL_SYSCALL(bool, sys_vibe_pattern_enqueue_step, (VAL, uint32_t, duration_ms), (VAL, bool, on)) {
  return vibe_pattern_enqueue_step(duration_ms, on);
}

PBL_SYSCALL(bool, sys_vibe_pattern_enqueue_step_scaled, (VAL, uint32_t, duration_ms),
            (VAL, uint8_t, scale)) {
  return vibe_pattern_enqueue_step_scaled(duration_ms, scale);
}

PBL_SYSCALL(bool, sys_vibe_pattern_enqueue_effect, (VAL, VibeEffect, effect),
            (VAL, uint8_t, scale)) {
  return vibe_pattern_enqueue_effect(effect, scale);
}

PBL_SYSCALL(void, sys_vibe_pattern_hold, (VAL, uint32_t, duration_ms), (VAL, uint8_t, scale)) {
  vibe_pattern_hold(duration_ms, scale);
}

PBL_SYSCALL(void, sys_vibe_pattern_trigger_start) {
  vibe_pattern_trigger_start();
}

PBL_SYSCALL(void, sys_vibe_pattern_clear) {
  if (from_user) {
    vibe_pattern_clear_for_owner((pebble_task_get_current() == PebbleTask_Worker)
                                     ? VibePatternOwner_Worker
                                     : VibePatternOwner_App);
    return;
  }

  vibe_pattern_clear();
}
