/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/cron/cron.h>
#include <pbl/drivers/als.h>
#include <pbl/drivers/backlight.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <clar.h>
#include <fake_rtc.h>
#include <fake_work.h>
#include <pebble/services/light.h>

// Stubs
///////////////////////////////////////////////////////////

// the time that the backlight remains on but there is zero user interaction
extern const uint32_t INACTIVE_LIGHT_TIMEOUT_MS;
// the time duration of the fade out
extern const uint32_t LIGHT_FADE_TIME_MS;
// number of fade-out steps
extern const uint32_t LIGHT_FADE_STEPS;

// Stubs
///////////////////////////////////////////////////////////

extern struct pbl_delayed_work *light_test_get_timer(void);

static struct pbl_delayed_work *s_light_timer;

static bool s_quantized;
static uint32_t s_counts[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_add(enum pbl_analytics_key key, int32_t amount) {
  s_counts[key] += amount;
}

static uint8_t s_backlight_brightness;
static bool s_backlight_enabled = true;
static uint32_t s_backlight_color;

int pbl_backlight_set_color(const struct pbl_backlight *bl, uint32_t rgb_color) {
  s_backlight_color = rgb_color;
  return 0;
}

BacklightBehaviour backlight_get_behaviour(void) {
  return BacklightBehaviour_On;
}

bool backlight_is_enabled(void) {
  return s_backlight_enabled;
}

static bool s_ambient_sensor_enabled;

bool backlight_is_ambient_sensor_enabled(void) {
  return s_ambient_sensor_enabled;
}

void backlight_set_enabled(bool enabled) {
  s_backlight_enabled = enabled;
}

void backlight_set_ambient_sensor_enabled(bool enabled) {
}

const struct pbl_backlight *const BACKLIGHT = nullptr;

int pbl_backlight_set_brightness(const struct pbl_backlight *bl, uint8_t brightness) {
  s_backlight_brightness = brightness;
  return 0;
}

uint8_t pbl_backlight_get_level(const struct pbl_backlight *bl, uint8_t brightness) {
  if (s_quantized && brightness > 0) {
    return 17 - PBL_DIV_ROUND_UP(brightness * 16, 100);
  }
  return brightness;
}

int pbl_backlight_refresh(const struct pbl_backlight *bl) {
  return 0;
}

bool backlight_is_motion_enabled(void) {
  return false;
}

static uint32_t s_als_raw;
static int s_als_read_ret;
static uint32_t s_als_compensation_gain;

int pbl_als_read(const struct pbl_als *als, uint32_t *level) {
  if (s_als_read_ret != 0) {
    return s_als_read_ret;
  }
  *level = s_als_raw;
  return 0;
}

uint32_t als_compensation_correct(uint32_t raw_level) {
  return raw_level * s_als_compensation_gain;
}

// From pref.h
uint32_t s_backlight_timeout_ms;
uint32_t backlight_get_timeout_ms(void) {
  return s_backlight_timeout_ms;
}
void backlight_set_timeout_ms(uint32_t timeout_ms) {
  PBL_ASSERTN(timeout_ms > 0);
  s_backlight_timeout_ms = timeout_ms;
}

uint16_t s_backlight_intensity;

uint8_t backlight_get_intensity(void) {
  return s_backlight_intensity;
}

void backlight_set_intensity(uint8_t percent_intensity) {
  PBL_ASSERTN(percent_intensity > 0 && percent_intensity <= 100);
  s_backlight_intensity = percent_intensity;
}

static bool s_day_night_enabled;
static uint32_t s_day_color = BACKLIGHT_COLOR_WARM_WHITE;
static uint32_t s_night_color = BACKLIGHT_COLOR_RED;
static uint16_t s_sunrise_minute;
static uint16_t s_sunset_minute;

bool backlight_day_night_color_is_enabled(void) {
  return s_day_night_enabled;
}

uint32_t backlight_get_default_color(void) {
  return s_day_color;
}

uint32_t backlight_get_night_color(void) {
  return s_night_color;
}

uint16_t backlight_get_sunrise_minute(void) {
  return s_sunrise_minute;
}

uint16_t backlight_get_sunset_minute(void) {
  return s_sunset_minute;
}

// Helper functions
///////////////////////////////////////////////////////////

static uint8_t get_expected_brightness() {
  return PBL_DIV_ROUND_UP(
      backlight_get_intensity() * (uint16_t)CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT, 100U);
}

static void check_on(void) {
  cl_assert_equal_i(s_backlight_brightness, get_expected_brightness());
  cl_assert(!fake_work_is_scheduled(s_light_timer));
}

static void check_on_timed(void) {
  cl_assert_equal_i(s_backlight_brightness, get_expected_brightness());
  cl_assert(fake_work_is_scheduled(s_light_timer));
}

// Go from timed to part way through fading
static void check_on_timed_and_consume_partial(void) {
  check_on_timed();

  fake_work_fire(s_light_timer);

  const uint8_t fade_brightness = 100 - (100 / LIGHT_FADE_STEPS);
  const uint8_t scaled_fade =
      PBL_DIV_ROUND_UP(fade_brightness * (uint16_t)CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT, 100U);
  cl_assert_equal_i(s_backlight_brightness, scaled_fade);
  cl_assert(fake_work_is_scheduled(s_light_timer));
}

static void check_on_timed_and_consume(void) {
  check_on_timed_and_consume_partial();

  // Fire the time repeatedly to take us through the remaining steps.
  while (s_backlight_brightness) {
    fake_work_fire(s_light_timer);
  }

  // We're at backlight off. There should be no more timers.
  cl_assert(!fake_work_is_scheduled(s_light_timer));
}

static void check_off(void) {
  cl_assert_equal_i(s_backlight_brightness, 0);
  cl_assert(!fake_work_is_scheduled(s_light_timer));
}

// Tests
///////////////////////////////////////////////////////////

static void prv_set_schedule(bool enabled, int sunrise_hour, int sunset_hour) {
  s_day_night_enabled = enabled;
  s_sunrise_minute = sunrise_hour * PBL_MIN_PER_HOUR;
  s_sunset_minute = sunset_hour * PBL_MIN_PER_HOUR;
  light_handle_color_prefs_changed();
}

static void prv_set_time_of_day(int hour, int minute) {
  fake_rtc_init(0, hour * PBL_SEC_PER_HOUR + minute * PBL_SEC_PER_MIN);
}

void test_light__initialize(void) {
  prv_set_time_of_day(12, 0);
  pbl_cron_init();
  light_init();
  light_allow(true);
  s_light_timer = light_test_get_timer();
  backlight_set_intensity(100);
  s_backlight_enabled = true;
  s_quantized = false;
  s_backlight_color = 0;
  s_ambient_sensor_enabled = false;
  s_als_raw = 0;
  s_als_read_ret = 0;
  s_als_compensation_gain = 1;
  prv_set_schedule(false, 6, 18);
}

void test_light__cleanup(void) {
  s_backlight_brightness = 0;
  s_backlight_enabled = true;
  pbl_cron_deinit();
  fake_work_cleanup();
}

void test_light__scales_getafix_presets_upward(void) {
  static const struct {
    uint8_t intensity;
    uint8_t scaled;
  } cases[] = {
    {0, 0}, {10, 3}, {25, 7}, {50, 13}, {100, 25},
  };

  for (size_t i = 0; i < PBL_ARRAY_SIZE(cases); i++) {
    s_backlight_intensity = cases[i].intensity;
    light_enable(true);
    cl_assert_equal_i(s_backlight_brightness, cases[i].scaled);
    light_enable(false);
  }
}

void test_light__button_press_and_release(void) {
  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

void test_light__motion_trial_tracks_hardware_steps(void) {
  memset(s_counts, 0, sizeof(s_counts));
  s_quantized = true;
  fake_rtc_set_ticks(PBL_TICK_HZ);
  backlight_set_intensity(25);
  light_enable(true);
  fake_rtc_set_ticks(3 * PBL_TICK_HZ);
  backlight_set_intensity(10);
  light_enable(true);
  fake_rtc_set_ticks(4 * PBL_TICK_HZ);
  light_enable(false);
  cl_assert_equal_i(s_counts[PBL_ANALYTICS_KEY(backlight_step1_ms)], 1000);
  cl_assert_equal_i(s_counts[PBL_ANALYTICS_KEY(backlight_step2_ms)], 2000);
}

void test_light__motion_respects_light_policy(void) {
  memset(s_counts, 0, sizeof(s_counts));
  s_backlight_enabled = false;
  light_enable_motion();
  check_off();
  s_backlight_enabled = true;
  light_enable_motion();
  check_on_timed();
  light_enable_motion();
  check_on_timed_and_consume();
  light_enable_interaction();
  check_on_timed_and_consume();
  cl_assert_equal_i(s_counts[PBL_ANALYTICS_KEY(backlight_wake_count)], 2);
  cl_assert_equal_i(s_counts[PBL_ANALYTICS_KEY(backlight_motion_wake_count)], 1);
  cl_assert_equal_i(s_counts[PBL_ANALYTICS_KEY(backlight_motion_extend_count)], 1);
  cl_assert_equal_i(s_counts[PBL_ANALYTICS_KEY(backlight_motion_blocked_count)], 1);
}

void test_light__light_enable_interaction(void) {
  light_enable_interaction();
  check_on_timed_and_consume();
}

void test_light__ambient_gate_ignores_screen_compensation(void) {
  s_ambient_sensor_enabled = true;
  light_set_dark_threshold(150);
  // Dim room behind a black sensor region: compensation scales 100 up to 1200.
  s_als_raw = 100;
  s_als_compensation_gain = 12;

  cl_assert_equal_i(light_get_ambient_lux(), 1200);
  cl_assert_equal_i(light_get_ambient_gate_lux(), 100);
  light_enable_interaction();
  check_on_timed_and_consume();
}

void test_light__ambient_read_error_is_not_cached_while_lit(void) {
  fake_rtc_set_ticks(1000);
  light_enable(true);

  // No sample available yet (e.g. the sensor's sampling is suspended)
  s_als_raw = 500;
  s_als_read_ret = -ENODATA;
  cl_assert_equal_i(light_get_ambient_lux(), 0);

  // The next successful read must not be masked by a cached 0
  s_als_read_ret = 0;
  cl_assert_equal_i(light_get_ambient_lux(), 500);
  cl_assert_equal_i(light_get_ambient_gate_lux(), 500);

  light_enable(false);
}

void test_light__ambient_gate_blocks_bright_room(void) {
  s_ambient_sensor_enabled = true;
  light_set_dark_threshold(150);
  s_als_raw = 200;

  light_enable_interaction();
  check_off();
}

void test_light__light_enable(void) {
  light_enable(true);
  check_on();

  light_enable(true);
  check_on();

  light_enable(false);
  check_off();

  light_enable(true);
  check_on();
}

void test_light__light_enable_plus_wrist_shake(void) {
  light_enable(true);
  check_on();

  light_enable_interaction();
  check_on();

  light_enable(false);
  check_off();

  light_enable_interaction();
  check_on_timed_and_consume();
}

void test_light__light_enable_plus_button_pressed(void) {
  light_enable(true);
  check_on();

  light_button_pressed();
  check_on();

  light_button_released();
  check_on();

  light_enable(false);
  check_off();

  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

void test_light__button_press_during_fading(void) {
  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume_partial();

  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

void test_light__toggle_disabled_while_button_pressed_turns_off_immediately(void) {
  light_button_pressed();
  check_on();

  light_toggle_enabled();
  cl_assert(!backlight_is_enabled());
  check_off();

  light_button_released();
  check_off();
}

void test_light__interaction_during_fading(void) {
  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume_partial();

  light_enable_interaction();
  check_on_timed_and_consume();
}

void test_light__touch_down_and_up(void) {
  light_touch_down();
  check_on_timed();

  light_touch_up();
  check_on_timed_and_consume();
}

void test_light__touch_hold_times_out(void) {
  // A resting contact (skin, bedding) must not keep the backlight on.
  light_touch_down();
  check_on_timed_and_consume();

  light_touch_up();
  check_off();
}

void test_light__touch_move_restarts_timeout(void) {
  light_touch_down();
  check_on_timed_and_consume_partial();

  light_touch_moved();
  check_on_timed_and_consume();

  light_touch_moved();
  check_on_timed();

  light_touch_up();
  check_on_timed_and_consume();
}

void test_light__touch_move_without_down_is_noop(void) {
  light_touch_moved();
  check_off();
}

void test_light__button_held_during_touch_keeps_light_on(void) {
  light_touch_down();
  light_button_pressed();
  check_on();

  light_touch_up();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

void test_light__touch_down_is_coalesced(void) {
  // Repeated touch-downs take one reference; one touch-up fully releases it.
  light_touch_down();
  check_on_timed();

  light_touch_down();
  check_on_timed();

  light_touch_up();
  check_on_timed_and_consume();

  light_button_pressed();
  check_on();
  light_button_released();
  check_on_timed_and_consume();
}

void test_light__touch_up_without_down_is_noop(void) {
  // A stray liftoff must not underflow the refcount or disturb the off state.
  light_touch_up();
  check_off();

  light_button_pressed();
  check_on();
  light_button_released();
  check_on_timed_and_consume();
}

void test_light__touch_hold_released_on_app_teardown(void) {
  // App teardown must release the hold so the backlight times out, not stick on.
  light_touch_down();
  check_on_timed();

  light_touch_up();
  light_reset_user_controlled_by_task(PebbleTask_App);

  check_on_timed_and_consume();
}

void test_light__touch_lit_period_is_tracked(void) {
  cl_assert(!light_is_lit_by_touch());

  light_touch_down();
  cl_assert(light_is_lit_by_touch());
  light_touch_up();
  cl_assert(light_is_lit_by_touch());

  // A deliberate wake takes the lit period over from touch.
  light_enable_interaction();
  cl_assert(!light_is_lit_by_touch());

  light_touch_down();
  light_touch_up();
  cl_assert(light_is_lit_by_touch());

  light_button_pressed();
  cl_assert(!light_is_lit_by_touch());
  light_button_released();
  check_on_timed_and_consume();

  cl_assert(!light_is_lit_by_touch());
}

void test_light__day_night_disabled_uses_default_color(void) {
  prv_set_time_of_day(23, 0);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_light__day_night_picks_color_from_schedule(void) {
  prv_set_schedule(true, 6, 18);

  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);
  light_enable(false);

  prv_set_time_of_day(23, 0);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_night_color);
  light_enable(false);

  prv_set_time_of_day(5, 59);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_night_color);
  light_enable(false);

  prv_set_time_of_day(6, 0);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);
}

void test_light__day_night_schedule_wraps_midnight(void) {
  prv_set_schedule(true, 22, 4);

  prv_set_time_of_day(2, 0);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);
  light_enable(false);

  prv_set_time_of_day(12, 0);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_night_color);
}

void test_light__day_night_equal_times_disable_schedule(void) {
  prv_set_schedule(true, 6, 6);

  prv_set_time_of_day(23, 0);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_light__day_night_schedules_cron_jobs(void) {
  prv_set_schedule(true, 6, 18);
  cl_assert_equal_i(pbl_cron_get_job_count(), 2);

  prv_set_schedule(false, 6, 18);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_light__day_night_cron_retints_lit_backlight(void) {
  prv_set_schedule(true, 6, 18);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);

  prv_set_time_of_day(18, 0);
  pbl_cron_wakeup();
  cl_assert_equal_i(s_backlight_color, s_night_color);
  cl_assert_equal_i(pbl_cron_get_job_count(), 2);

  fake_rtc_init(0, PBL_SEC_PER_DAY + 6 * PBL_SEC_PER_HOUR);
  pbl_cron_wakeup();
  cl_assert_equal_i(s_backlight_color, s_day_color);
  cl_assert_equal_i(pbl_cron_get_job_count(), 2);
}

void test_light__day_night_clock_change_retints_lit_backlight(void) {
  prv_set_schedule(true, 6, 18);
  light_enable(true);
  cl_assert_equal_i(s_backlight_color, s_day_color);

  prv_set_time_of_day(23, 0);
  light_handle_clock_change();
  cl_assert_equal_i(s_backlight_color, s_night_color);
}
