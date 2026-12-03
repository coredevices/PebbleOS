/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/sensor.h>
#include <pbl/drivers/vibe.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <applib/ui/vibes.h>
#include <clar.h>
#include <fake_events.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_rtc.h>
#include <fake_work.h>
#include <pebble/services/vibe_pattern.h>

static struct pbl_mutex *s_last_locked_mutex;
static struct pbl_mutex *s_history_mutex;
static void (*s_before_history_lock)(void);

void pbl_mutex_init(struct pbl_mutex *mutex) {
}

void pbl_mutex_deinit(struct pbl_mutex *mutex) {
}

int pbl_mutex_lock_lr(struct pbl_mutex *mutex, pbl_timeout_t timeout, uintptr_t lr) {
  if (mutex == s_history_mutex && s_before_history_lock) {
    void (*callback)(void) = s_before_history_lock;
    s_before_history_lock = NULL;
    callback();
  }
  s_last_locked_mutex = mutex;
  return 0;
}

void pbl_mutex_unlock(struct pbl_mutex *mutex) {
}

bool pbl_mutex_is_owner(const struct pbl_mutex *mutex) {
  return true;
}

void pbl_mutex_assert_held(const struct pbl_mutex *mutex, bool held) {
}

// declarations
bool sys_vibe_pattern_enqueue_step_raw(uint32_t step_duration_ms, int32_t strength);
bool sys_vibe_pattern_enqueue_step(uint32_t step_duration_ms, bool on);
void sys_vibe_pattern_trigger_start(void);
void sys_vibe_pattern_clear(void);
void sys_vibe_history_start_collecting(void);
void sys_vibe_history_stop_collecting(void);
bool sys_vibe_history_was_vibrating(uint64_t time_search);
int32_t sys_vibe_get_vibe_strength(void);

// stub
static bool s_vibe_on = false;
static int s_vibe_ctl_count = 0;
static int8_t s_last_strength_set = 0;
static int s_strength_set_count = 0;

const struct pbl_vibe *const VIBE = nullptr;

int pbl_vibe_start(const struct pbl_vibe *vibe, int8_t strength) {
  s_last_strength_set = strength;
  s_strength_set_count++;
  s_vibe_on = true;
  s_vibe_ctl_count++;
  return 0;
}

int pbl_vibe_stop(const struct pbl_vibe *vibe) {
  s_vibe_on = false;
  s_vibe_ctl_count++;
  return 0;
}

const struct pbl_sensor *const ACCEL = nullptr;

int pbl_sensor_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  *val = 32;
  return 0;
}

// helpers
static uint64_t prv_get_current_time() {
  return pbl_realtime_ms();
}

//! Snap the fake RTC's tick counter to the smallest value whose floored
//! conversion `(ticks * 1000) / PBL_TICK_HZ` matches the current wall ms.
//! vibe_pattern's drift-compensating scheduler runs that floor on the elapsed
//! tick delta; if we leave ticks unaligned, each step's converted elapsed_ms
//! drifts by ±1 from the wall clock the timer fires against and `prv_confirm_history`
//! starts mis-attributing segment boundaries.
static void prv_snap_ticks_to_wall(void) {
  const uint64_t wall_ms = prv_get_current_time();
  fake_rtc_set_ticks(PBL_DIV_ROUND_UP(wall_ms * PBL_TICK_HZ, PBL_MSEC_PER_SEC));
}

static void prv_run_vibes() {
  struct pbl_delayed_work *timer = fake_work_get_next();
  while (timer != nullptr) {
    fake_rtc_increment_time_ms(fake_work_timeout_ms(timer));
    prv_snap_ticks_to_wall();
    fake_work_fire(timer);
    timer = fake_work_get_next();
  }
}

static bool prv_confirm_history(const VibePattern pattern, int64_t start_time) {
  int64_t time = start_time;
  bool enabled = true;
  for (size_t i = 0; i < pattern.num_segments; i++) {
    for (int64_t time_offset = 1; time_offset < pattern.durations[i]; time_offset += 1) {
      if (sys_vibe_history_was_vibrating(time + time_offset) != enabled) {
        return false;
      }
    }
    time += pattern.durations[i];
    enabled = !enabled;
  }
  return true;
}

// unit test code
void test_vibe__initialize(void) {
  s_history_mutex = NULL;
  s_before_history_lock = NULL;
  vibes_init();
  fake_rtc_init(0, 100);
  prv_snap_ticks_to_wall();
  s_last_strength_set = 0;
  s_strength_set_count = 0;
  s_vibe_on = false;
  s_vibe_ctl_count = 0;
}

void test_vibe__cleanup(void) {
}

void test_vibe__check_vibe_history(void) {
  // test builtin vibe
  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  prv_run_vibes();
  cl_assert(sys_vibe_history_was_vibrating(prv_get_current_time() - 1));
  sys_vibe_history_stop_collecting();

  // test custom vibe
  const uint32_t custom_pattern_durations[] = {10, 12, 100, 123, 25, 5};
  const VibePattern custom_pattern = (VibePattern){
    .durations = custom_pattern_durations,
    .num_segments = PBL_ARRAY_SIZE(custom_pattern_durations)
  };
  uint64_t time_start = prv_get_current_time();
  sys_vibe_history_start_collecting();
  vibes_enqueue_custom_pattern(custom_pattern);
  prv_run_vibes();
  cl_assert(prv_confirm_history(custom_pattern, time_start));
  sys_vibe_history_stop_collecting();
}

void test_vibe__check_vibe_history_multiple(void) {
  const uint32_t custom_pattern_durations_1[] = {10, 12, 100, 123, 25, 5};
  const uint32_t custom_pattern_durations_2[] = {24, 50, 130, 112, 52, 9};
  const VibePattern custom_pattern_1 = (VibePattern){
    .durations = custom_pattern_durations_1,
    .num_segments = PBL_ARRAY_SIZE(custom_pattern_durations_1)
  };
  const VibePattern custom_pattern_2 = (VibePattern){
    .durations = custom_pattern_durations_2,
    .num_segments = PBL_ARRAY_SIZE(custom_pattern_durations_2)
  };

  sys_vibe_history_start_collecting();
  uint64_t time_start_1 = prv_get_current_time();
  vibes_enqueue_custom_pattern(custom_pattern_1);
  prv_run_vibes();
  uint64_t time_start_2 = prv_get_current_time();
  vibes_enqueue_custom_pattern(custom_pattern_2);
  prv_run_vibes();
  cl_assert(prv_confirm_history(custom_pattern_1, time_start_1));
  cl_assert(prv_confirm_history(custom_pattern_2, time_start_2));
  sys_vibe_history_stop_collecting();
}

void test_vibe__history_stop_during_active_pulse_reclaims_history(void) {
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  cl_assert(s_vibe_on);
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 2);

  sys_vibe_history_stop_collecting();
  cl_assert(s_vibe_on);
  cl_assert(!sys_vibe_history_was_vibrating(prv_get_current_time()));
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 1);

  sys_vibe_pattern_clear();
  cl_assert(!s_vibe_on);
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline);
}

void test_vibe__history_restart_after_active_stop_stays_bounded(void) {
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline);

  sys_vibe_history_start_collecting();
  for (unsigned int i = 0; i < 100; i++) {
    fake_rtc_increment_time_ms(30000);
    prv_snap_ticks_to_wall();
    vibes_long_pulse();
    prv_run_vibes();
    cl_assert(!s_vibe_on);
    cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 1);
  }
  sys_vibe_history_stop_collecting();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline);
}

void test_vibe__history_prunes_old_entries_and_preserves_active_pulse(void) {
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  const uint64_t old_time = prv_get_current_time();
  vibes_long_pulse();
  prv_run_vibes();
  cl_assert(sys_vibe_history_was_vibrating(old_time));

  fake_rtc_increment_time_ms(30000);
  prv_snap_ticks_to_wall();
  const uint64_t active_time = prv_get_current_time();
  vibes_long_pulse();
  cl_assert(s_vibe_on);
  cl_assert(!sys_vibe_history_was_vibrating(old_time));
  cl_assert(sys_vibe_history_was_vibrating(active_time));
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 2);

  prv_run_vibes();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 1);
  sys_vibe_history_stop_collecting();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline);
}

void test_vibe__history_stop_before_start_event_lock_does_not_append(void) {
  sys_vibe_history_stop_collecting();
  s_history_mutex = s_last_locked_mutex;
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  // Collection stops on another task before this event acquires its lock.
  s_before_history_lock = sys_vibe_history_stop_collecting;
  vibes_long_pulse();
  cl_assert(s_before_history_lock == NULL);
  cl_assert(s_vibe_on);
  cl_assert(!sys_vibe_history_was_vibrating(prv_get_current_time()));
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 1);

  sys_vibe_pattern_clear();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline);
}

void test_vibe__history_stop_before_end_event_lock_does_not_use_freed_entry(void) {
  sys_vibe_history_stop_collecting();
  s_history_mutex = s_last_locked_mutex;
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline + 2);

  s_before_history_lock = sys_vibe_history_stop_collecting;
  sys_vibe_pattern_clear();
  cl_assert(s_before_history_lock == NULL);
  cl_assert(!s_vibe_on);
  cl_assert(!sys_vibe_history_was_vibrating(prv_get_current_time()));
  cl_assert_equal_i(fake_pbl_malloc_num_net_allocs(), baseline);
}

void test_vibe__custom_pattern_with_amplitudes(void) {
  const uint32_t durations[] = {200, 100, 400};
  const uint32_t amplitudes[] = {80, 50, 20};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  // Pattern engine turns motor off via vibe_ctl(false) at end
  cl_assert_equal_b(s_vibe_on, false);
  // All 3 segments set strength (no alternation — every segment has an amplitude)
  cl_assert(s_strength_set_count >= 3);
}

void test_vibe__custom_pattern_with_amplitudes_clamped(void) {
  const uint32_t durations[] = {100};
  const uint32_t amplitudes[] = {200}; // exceeds 100, should be clamped
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  cl_assert_equal_b(s_vibe_on, false);
  // Clamped to 100, verify it was set
  cl_assert_equal_i(s_last_strength_set, 100);
}

void test_vibe__custom_pattern_with_null_amplitudes(void) {
  const uint32_t durations[] = {100};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = nullptr,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  // Should return without crashing (early return on null amplitudes)
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  cl_assert_equal_i(s_strength_set_count, 0);
  cl_assert_equal_i(s_vibe_ctl_count, 0);
}

void test_vibe__custom_pattern_with_amplitudes_null_durations(void) {
  const uint32_t amplitudes[] = {80};
  const VibePatternWithAmplitudes pattern = {
    .durations = nullptr,
    .amplitudes = amplitudes,
    .num_segments = 1,
  };
  // Should return without crashing (early return on null durations)
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  cl_assert_equal_i(s_strength_set_count, 0);
  cl_assert_equal_i(s_vibe_ctl_count, 0);
}

void test_vibe__custom_pattern_with_amplitudes_single(void) {
  const uint32_t durations[] = {300};
  const uint32_t amplitudes[] = {50};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = 1,
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  cl_assert_equal_b(s_vibe_on, false);
  cl_assert_equal_i(s_last_strength_set, 50);
}

void test_vibe__custom_pattern_with_zero_amplitude(void) {
  const uint32_t durations[] = {200, 100, 300};
  const uint32_t amplitudes[] = {0, 0, 100};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  cl_assert_equal_b(s_vibe_on, false);
  // Amplitude 0 segments use vibe_ctl(false), not vibe_set_strength(0),
  // so only the non-zero segment (100) calls vibe_set_strength
  cl_assert(s_strength_set_count >= 1);
  // Last segment had amplitude 100
  cl_assert_equal_i(s_last_strength_set, 100);
}

void test_vibe__custom_pattern_with_amplitudes_verifies_strength(void) {
  const uint32_t durations[] = {100, 50, 100};
  const uint32_t amplitudes[] = {75, 50, 25};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  // vibe_set_strength called for all 3 segments (75, 50, 25)
  cl_assert(s_strength_set_count >= 3);
  // Last strength set was 25 (third segment)
  cl_assert_equal_i(s_last_strength_set, 25);
  // Motor is off after pattern completes
  cl_assert_equal_b(s_vibe_on, false);
}

// A vibe started on the App task defaults to VibePatternOwner_App; a clear for a
// different owner is a no-op, and app cleanup (VibePatternOwner_App) stops it.
void test_vibe__clear_for_owner_scopes_to_owner(void) {
  // Start a pattern as the App task, left in progress (don't run timers).
  stub_pebble_tasks_set_current(PebbleTask_App);
  cl_assert(sys_vibe_pattern_enqueue_step_raw(1000, 100));
  sys_vibe_pattern_trigger_start();
  cl_assert_equal_b(s_vibe_on, true);

  // A clear for a different owner is a no-op: the pattern keeps running.
  vibe_pattern_clear_for_owner(VibePatternOwner_Notification);
  cl_assert_equal_b(s_vibe_on, true);

  // A clear for the owning source stops it.
  vibe_pattern_clear_for_owner(VibePatternOwner_App);
  cl_assert_equal_b(s_vibe_on, false);

  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
}

// sys_vibe_pattern_clear is unconditional regardless of owner.
void test_vibe__clear_ignores_owner(void) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  cl_assert(sys_vibe_pattern_enqueue_step_raw(1000, 100));
  sys_vibe_pattern_trigger_start();
  cl_assert_equal_b(s_vibe_on, true);

  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
  sys_vibe_pattern_clear();
  cl_assert_equal_b(s_vibe_on, false);
}

void test_vibe__custom_pattern_ramp_down(void) {
  const uint32_t durations[] = {200, 200, 200, 200};
  const uint32_t amplitudes[] = {100, 75, 50, 25};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  // All 4 segments set strength
  cl_assert(s_strength_set_count >= 4);
  // Last strength was 25
  cl_assert_equal_i(s_last_strength_set, 25);
  // Motor is off after pattern completes
  cl_assert_equal_b(s_vibe_on, false);
}
