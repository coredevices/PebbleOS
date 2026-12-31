/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/haptics.h>
#include <pbl/drivers/sensor.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_rtc.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/applib/ui/vibes.h>
#include <pebble/applib/ui/vibes_private.h>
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
bool sys_vibe_pattern_enqueue_step_scaled(uint32_t step_duration_ms, uint8_t scale);
bool sys_vibe_pattern_enqueue_effect(VibeEffect effect, uint8_t scale);
void sys_vibe_pattern_hold(uint32_t duration_ms, uint8_t scale);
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

const struct pbl_haptics *const HAPTICS = nullptr;

static struct pbl_haptics_props s_props = {
  .caps = PBL_HAPTICS_CAP_AMPLITUDE,
};
static uint8_t s_last_primitive;
static int s_play_count;

const struct pbl_haptics_props *pbl_haptics_get_props(const struct pbl_haptics *haptics) {
  return &s_props;
}

int pbl_haptics_off(const struct pbl_haptics *haptics) {
  s_vibe_on = false;
  s_vibe_ctl_count++;
  return 0;
}

int pbl_haptics_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  if (amplitude == 0) {
    return pbl_haptics_off(haptics);
  }
  s_last_strength_set = amplitude;
  s_strength_set_count++;
  s_vibe_on = true;
  s_vibe_ctl_count++;
  return 0;
}

int pbl_haptics_play(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
                     uint8_t scale, uint32_t *duration_ms) {
  s_last_primitive = primitive;
  s_last_strength_set = scale;
  s_play_count++;
  *duration_ms = 30;
  return 0;
}

uint64_t pbl_uptime_ms(void) {
  return pbl_uptime_ticks() * 1000U / PBL_TICK_HZ;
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

// The first step of a pattern starts from the work queue
static void prv_start_vibes(void) {
  struct pbl_delayed_work *timer = fake_work_get_next();
  pbl_test_assert(timer != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(timer), 0);
  fake_work_fire(timer);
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
PBL_TEST_SETUP(vibe) {
  s_history_mutex = NULL;
  s_before_history_lock = NULL;
  vibes_init();
  fake_rtc_init(0, 100);
  prv_snap_ticks_to_wall();
  s_last_strength_set = 0;
  s_strength_set_count = 0;
  s_vibe_on = false;
  s_vibe_ctl_count = 0;
  s_play_count = 0;
  s_props.primitives = 0;
}

PBL_TEST_TEARDOWN(vibe) {
  sys_vibe_pattern_clear();
  fake_work_cleanup();
}

PBL_TEST(vibe, check_vibe_history) {
  // test builtin vibe
  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  prv_run_vibes();
  pbl_test_assert(sys_vibe_history_was_vibrating(prv_get_current_time() - 1));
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
  pbl_test_assert(prv_confirm_history(custom_pattern, time_start));
  sys_vibe_history_stop_collecting();
}

PBL_TEST(vibe, check_vibe_history_multiple) {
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
  pbl_test_assert(prv_confirm_history(custom_pattern_1, time_start_1));
  pbl_test_assert(prv_confirm_history(custom_pattern_2, time_start_2));
  sys_vibe_history_stop_collecting();
}

PBL_TEST(vibe, history_stop_during_active_pulse_reclaims_history) {
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  prv_start_vibes();
  pbl_test_assert(s_vibe_on);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 2);

  sys_vibe_history_stop_collecting();
  pbl_test_assert(s_vibe_on);
  pbl_test_assert(!sys_vibe_history_was_vibrating(prv_get_current_time()));
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 1);

  sys_vibe_pattern_clear();
  pbl_test_assert(!s_vibe_on);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
}

PBL_TEST(vibe, history_restart_after_active_stop_stays_bounded) {
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  prv_start_vibes();
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);

  sys_vibe_history_start_collecting();
  for (unsigned int i = 0; i < 100; i++) {
    fake_rtc_increment_time_ms(30000);
    prv_snap_ticks_to_wall();
    vibes_long_pulse();
    prv_run_vibes();
    pbl_test_assert(!s_vibe_on);
    pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 1);
  }
  sys_vibe_history_stop_collecting();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
}

PBL_TEST(vibe, history_prunes_old_entries_and_preserves_active_pulse) {
  sys_vibe_history_stop_collecting();
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  const uint64_t old_time = prv_get_current_time();
  vibes_long_pulse();
  prv_run_vibes();
  pbl_test_assert(sys_vibe_history_was_vibrating(old_time));

  fake_rtc_increment_time_ms(30000);
  prv_snap_ticks_to_wall();
  const uint64_t active_time = prv_get_current_time();
  vibes_long_pulse();
  prv_start_vibes();
  pbl_test_assert(s_vibe_on);
  pbl_test_assert(!sys_vibe_history_was_vibrating(old_time));
  pbl_test_assert(sys_vibe_history_was_vibrating(active_time));
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 2);

  prv_run_vibes();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 1);
  sys_vibe_history_stop_collecting();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
}

PBL_TEST(vibe, history_stop_before_start_event_lock_does_not_append) {
  sys_vibe_history_stop_collecting();
  s_history_mutex = s_last_locked_mutex;
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  // Collection stops on another task before this event acquires its lock.
  s_before_history_lock = sys_vibe_history_stop_collecting;
  vibes_long_pulse();
  prv_start_vibes();
  pbl_test_assert(s_before_history_lock == NULL);
  pbl_test_assert(s_vibe_on);
  pbl_test_assert(!sys_vibe_history_was_vibrating(prv_get_current_time()));
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 1);

  sys_vibe_pattern_clear();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
}

PBL_TEST(vibe, history_stop_before_end_event_lock_does_not_use_freed_entry) {
  sys_vibe_history_stop_collecting();
  s_history_mutex = s_last_locked_mutex;
  sys_vibe_pattern_clear();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  sys_vibe_history_start_collecting();
  vibes_long_pulse();
  prv_start_vibes();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 2);

  s_before_history_lock = sys_vibe_history_stop_collecting;
  sys_vibe_pattern_clear();
  pbl_test_assert(s_before_history_lock == NULL);
  pbl_test_assert(!s_vibe_on);
  pbl_test_assert(!sys_vibe_history_was_vibrating(prv_get_current_time()));
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
}

PBL_TEST(vibe, custom_pattern_with_amplitudes) {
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
  pbl_test_assert_eq(s_vibe_on, false);
  // All 3 segments set strength (no alternation — every segment has an amplitude)
  pbl_test_assert(s_strength_set_count >= 3);
}

PBL_TEST(vibe, custom_pattern_with_amplitudes_clamped) {
  const uint32_t durations[] = {100};
  const uint32_t amplitudes[] = {200}; // exceeds 100, should be clamped
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
  // Clamped to 100, verify it was set
  pbl_test_assert_eq(s_last_strength_set, 100);
}

PBL_TEST(vibe, custom_pattern_with_null_amplitudes) {
  const uint32_t durations[] = {100};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = nullptr,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  // Should return without crashing (early return on null amplitudes)
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  pbl_test_assert_eq(s_strength_set_count, 0);
  pbl_test_assert_eq(s_vibe_ctl_count, 0);
}

PBL_TEST(vibe, custom_pattern_with_amplitudes_null_durations) {
  const uint32_t amplitudes[] = {80};
  const VibePatternWithAmplitudes pattern = {
    .durations = nullptr,
    .amplitudes = amplitudes,
    .num_segments = 1,
  };
  // Should return without crashing (early return on null durations)
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  pbl_test_assert_eq(s_strength_set_count, 0);
  pbl_test_assert_eq(s_vibe_ctl_count, 0);
}

PBL_TEST(vibe, custom_pattern_with_amplitudes_single) {
  const uint32_t durations[] = {300};
  const uint32_t amplitudes[] = {50};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = 1,
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
  pbl_test_assert_eq(s_last_strength_set, 50);
}

PBL_TEST(vibe, custom_pattern_with_zero_amplitude) {
  const uint32_t durations[] = {200, 100, 300};
  const uint32_t amplitudes[] = {0, 0, 100};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = amplitudes,
    .num_segments = PBL_ARRAY_SIZE(durations),
  };
  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
  // Amplitude 0 segments use vibe_ctl(false), not vibe_set_strength(0),
  // so only the non-zero segment (100) calls vibe_set_strength
  pbl_test_assert(s_strength_set_count >= 1);
  // Last segment had amplitude 100
  pbl_test_assert_eq(s_last_strength_set, 100);
}

PBL_TEST(vibe, custom_pattern_with_amplitudes_verifies_strength) {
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
  pbl_test_assert(s_strength_set_count >= 3);
  // Last strength set was 25 (third segment)
  pbl_test_assert_eq(s_last_strength_set, 25);
  // Motor is off after pattern completes
  pbl_test_assert_eq(s_vibe_on, false);
}

// A vibe started on the App task defaults to VibePatternOwner_App; a clear for a
// different owner is a no-op, and app cleanup (VibePatternOwner_App) stops it.
PBL_TEST(vibe, clear_for_owner_scopes_to_owner) {
  // Start a pattern as the App task, left in progress (don't run timers).
  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(sys_vibe_pattern_enqueue_step_raw(1000, 100));
  sys_vibe_pattern_trigger_start();
  prv_start_vibes();
  pbl_test_assert_eq(s_vibe_on, true);

  // A clear for a different owner is a no-op: the pattern keeps running.
  vibe_pattern_clear_for_owner(VibePatternOwner_Notification);
  pbl_test_assert_eq(s_vibe_on, true);

  // A clear for the owning source stops it.
  vibe_pattern_clear_for_owner(VibePatternOwner_App);
  pbl_test_assert_eq(s_vibe_on, false);

  stub_pebble_tasks_set_current(PebbleTask_Main);
}

// sys_vibe_pattern_clear is unconditional regardless of owner.
PBL_TEST(vibe, clear_ignores_owner) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(sys_vibe_pattern_enqueue_step_raw(1000, 100));
  sys_vibe_pattern_trigger_start();
  prv_start_vibes();
  pbl_test_assert_eq(s_vibe_on, true);

  stub_pebble_tasks_set_current(PebbleTask_Main);
  sys_vibe_pattern_clear();
  pbl_test_assert_eq(s_vibe_on, false);
}

PBL_TEST(vibe, custom_pattern_ramp_down) {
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
  pbl_test_assert(s_strength_set_count >= 4);
  // Last strength was 25
  pbl_test_assert_eq(s_last_strength_set, 25);
  // Motor is off after pattern completes
  pbl_test_assert_eq(s_vibe_on, false);
}

static void prv_check_amplitude(int32_t default_strength, uint32_t amplitude, int8_t expected) {
  const uint32_t durations[] = {200};
  const VibePatternWithAmplitudes pattern = {
    .durations = durations,
    .amplitudes = &amplitude,
    .num_segments = 1,
  };
  vibes_set_default_vibe_strength(default_strength);

  vibes_enqueue_custom_pattern_with_amplitudes(pattern);
  prv_run_vibes();

  pbl_test_assert_eq(s_last_strength_set, expected);

  vibes_set_default_vibe_strength(VIBE_STRENGTH_MAX);
}

PBL_TEST(vibe, custom_pattern_amplitude_scales_the_default_strength) {
  prv_check_amplitude(40, 100, 40);
  prv_check_amplitude(60, 50, 30);
  prv_check_amplitude(60, 300, 60);
}

PBL_TEST(vibe, raw_step_ignores_the_default_strength) {
  vibes_set_default_vibe_strength(40);

  pbl_test_assert(sys_vibe_pattern_enqueue_step_raw(100, 50));
  sys_vibe_pattern_trigger_start();
  prv_run_vibes();

  pbl_test_assert_eq(s_last_strength_set, 50);

  vibes_set_default_vibe_strength(VIBE_STRENGTH_MAX);
}

PBL_TEST(vibe, effect_plays_primitive_at_default_strength) {
  s_props.primitives = PBL_BIT(PBL_HAPTICS_PRIMITIVE_CLICK);
  vibes_set_default_vibe_strength(60);

  vibes_play_effect(VibeEffect_Click);
  prv_run_vibes();

  pbl_test_assert_eq(s_play_count, 1);
  pbl_test_assert_eq(s_last_primitive, PBL_HAPTICS_PRIMITIVE_CLICK);
  pbl_test_assert_eq(s_last_strength_set, 60);
  pbl_test_assert_eq(s_vibe_on, false);

  vibes_set_default_vibe_strength(VIBE_STRENGTH_MAX);
}

PBL_TEST(vibe, effect_without_primitive_is_a_pulse) {
  vibes_play_effect(VibeEffect_Thud);
  prv_start_vibes();

  pbl_test_assert_eq(s_play_count, 0);
  pbl_test_assert_eq(s_vibe_on, true);
  pbl_test_assert_eq(s_last_strength_set, VIBE_STRENGTH_MAX);

  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
}

PBL_TEST(vibe, scaled_effect_scales_the_default_strength) {
  s_props.primitives = PBL_BIT(PBL_HAPTICS_PRIMITIVE_TICK);
  vibes_set_default_vibe_strength(60);

  vibes_play_effect_scaled(VibeEffect_Tick, 50);
  prv_run_vibes();

  pbl_test_assert_eq(s_play_count, 1);
  pbl_test_assert_eq(s_last_strength_set, 30);

  vibes_set_default_vibe_strength(VIBE_STRENGTH_MAX);
}

PBL_TEST(vibe, invalid_effect_is_rejected) {
  pbl_test_assert(!sys_vibe_pattern_enqueue_effect((VibeEffect)3, 100));
}

PBL_TEST(vibe, negative_strength_is_a_pause) {
  pbl_test_assert(sys_vibe_pattern_enqueue_step_raw(100, 100));
  pbl_test_assert(sys_vibe_pattern_enqueue_step_raw(50, -100));
  sys_vibe_pattern_trigger_start();
  prv_start_vibes();
  pbl_test_assert_eq(s_vibe_on, true);

  struct pbl_delayed_work *timer = fake_work_get_next();
  fake_rtc_increment_time_ms(fake_work_timeout_ms(timer));
  prv_snap_ticks_to_wall();
  fake_work_fire(timer);
  pbl_test_assert_eq(s_vibe_on, false);
  pbl_test_assert_eq(s_strength_set_count, 1);
}

PBL_TEST(vibe, pattern_is_freed_when_done_or_cleared) {
  sys_vibe_history_stop_collecting();
  const int baseline = fake_pbl_malloc_num_net_allocs();

  vibes_short_pulse();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline + 1);
  prv_run_vibes();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);

  vibes_short_pulse();
  prv_start_vibes();
  vibes_cancel();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
  pbl_test_assert_eq(s_vibe_on, false);
}

PBL_TEST(vibe, hold_vibrates_for_a_time) {
  const int baseline = fake_pbl_malloc_num_net_allocs();

  vibes_hold(70, 50);
  prv_start_vibes();
  pbl_test_assert_eq(s_vibe_on, true);
  pbl_test_assert_eq(s_last_strength_set, 50);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 70);

  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), baseline);
}

PBL_TEST(vibe, hold_again_changes_strength_without_stopping) {
  vibes_hold(70, 50);
  prv_start_vibes();
  const int ctl_count = s_vibe_ctl_count;

  fake_rtc_increment_time_ms(40);
  prv_snap_ticks_to_wall();
  vibes_hold(70, 20);
  prv_start_vibes();

  // One more call to the driver, a new strength, and no stop in between
  pbl_test_assert_eq(s_vibe_ctl_count, ctl_count + 1);
  pbl_test_assert_eq(s_vibe_on, true);
  pbl_test_assert_eq(s_last_strength_set, 20);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 70);

  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
}

// A pattern is not a hold: one of the same owner, such as a notification's score while a menu is
// pulled, plays on.
PBL_TEST(vibe, hold_does_not_take_over_a_pattern_of_the_same_owner) {
  vibes_long_pulse();
  prv_start_vibes();

  vibes_hold(70, 20);

  pbl_test_assert_eq(s_last_strength_set, VIBE_STRENGTH_MAX);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 500);
  prv_run_vibes();
  pbl_test_assert_eq(s_vibe_on, false);
}

// Nor one that is queued and still to be started.
PBL_TEST(vibe, hold_does_not_drop_a_queued_pattern) {
  vibes_hold(70, 20);
  prv_start_vibes();
  prv_run_vibes();

  sys_vibe_pattern_enqueue_step(500, true);
  vibes_hold(70, 20);
  pbl_test_assert_eq(s_vibe_on, false);

  sys_vibe_pattern_trigger_start();
  prv_start_vibes();
  pbl_test_assert_eq(s_last_strength_set, VIBE_STRENGTH_MAX);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 500);
}

PBL_TEST(vibe, hold_does_not_take_over_another_owner) {
  vibe_pattern_set_owner(VibePatternOwner_Alarm);
  vibes_long_pulse();
  prv_start_vibes();

  stub_pebble_tasks_set_current(PebbleTask_App);
  vibes_hold(70, 20);
  stub_pebble_tasks_set_current(PebbleTask_Main);

  pbl_test_assert_eq(s_last_strength_set, VIBE_STRENGTH_MAX);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 500);
}
