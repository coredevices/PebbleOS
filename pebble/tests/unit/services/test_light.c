/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdlib.h>

#include <pbl/cron/cron.h>
#include <pbl/drivers/als.h>
#include <pbl/drivers/backlight.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/solar.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <fake_rtc.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/services/light.h>

// Stubs
///////////////////////////////////////////////////////////

// the time that the backlight remains on but there is zero user interaction
extern const uint32_t INACTIVE_LIGHT_TIMEOUT_MS;
// the time duration of the fade out
extern const uint32_t LIGHT_FADE_TIME_MS;
// number of fade-out steps
extern const uint8_t LIGHT_FADE_STEPS;

// Stubs
///////////////////////////////////////////////////////////

extern struct pbl_delayed_work *light_test_get_timer(void);

static struct pbl_delayed_work *s_light_timer;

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

static bool s_circadian_enabled;
static BacklightCircadian s_circadian;

bool backlight_circadian_is_enabled(void) {
  return s_circadian_enabled;
}

const BacklightCircadian *backlight_get_circadian(void) {
  return &s_circadian;
}

static BacklightColorTransition s_transition;

BacklightColorTransition backlight_get_color_transition(void) {
  return s_transition;
}

//! Local time's distance from UTC
static int s_utc_offset_minutes;

void clock_get_time_tm(struct pbl_tm *time_tm) {
  const time_t local = pbl_realtime() + s_utc_offset_minutes * PBL_SEC_PER_MIN;
  pbl_gmtime_r(&local, time_tm);
}

// Helper functions
///////////////////////////////////////////////////////////

static uint8_t get_expected_brightness() {
  return PBL_DIV_ROUND_UP(
      backlight_get_intensity() * (uint16_t)CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT, 100U);
}

static void check_on(void) {
  pbl_test_assert_eq(s_backlight_brightness, get_expected_brightness());
  pbl_test_assert(!fake_work_is_scheduled(s_light_timer));
}

static void check_on_timed(void) {
  pbl_test_assert_eq(s_backlight_brightness, get_expected_brightness());
  pbl_test_assert(fake_work_is_scheduled(s_light_timer));
}

// Go from timed to part way through fading
static void check_on_timed_and_consume_partial(void) {
  check_on_timed();

  fake_work_fire(s_light_timer);

  const uint8_t fade_brightness = 100 - (100 / LIGHT_FADE_STEPS);
  const uint8_t scaled_fade =
      PBL_DIV_ROUND_UP(fade_brightness * (uint16_t)CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT, 100U);
  pbl_test_assert_eq(s_backlight_brightness, scaled_fade);
  pbl_test_assert(fake_work_is_scheduled(s_light_timer));
}

static void check_on_timed_and_consume(void) {
  check_on_timed_and_consume_partial();

  // Fire the time repeatedly to take us through the remaining steps.
  while (s_backlight_brightness) {
    fake_work_fire(s_light_timer);
  }

  // We're at backlight off. There should be no more timers.
  pbl_test_assert(!fake_work_is_scheduled(s_light_timer));
}

static void check_off(void) {
  pbl_test_assert_eq(s_backlight_brightness, 0);
  pbl_test_assert(!fake_work_is_scheduled(s_light_timer));
}

// Tests
///////////////////////////////////////////////////////////

//! The default keyframes at full brightness, so that colors read as chosen
static BacklightCircadian prv_undimmed_default(void) {
  BacklightCircadian config = BACKLIGHT_CIRCADIAN_DEFAULT;
  for (int i = 0; i < config.count; i++) {
    config.keyframes[i].dim = 0;
  }
  return config;
}

//! The defaults with a sunrise keyframe added last, at index 4
static BacklightCircadian prv_undimmed_with_sunrise(void) {
  BacklightCircadian config = prv_undimmed_default();
  config.keyframes[config.count++] =
      (BacklightKeyframe){.anchor = BacklightAnchor_Sunrise, .color = BACKLIGHT_COLOR_WARM_WHITE};
  return config;
}

static void prv_set_schedule(bool enabled, int sunrise_hour, int sunset_hour) {
  s_day_night_enabled = enabled;
  s_sunrise_minute = sunrise_hour * PBL_MIN_PER_HOUR;
  s_sunset_minute = sunset_hour * PBL_MIN_PER_HOUR;
  light_handle_color_prefs_changed();
}

static void prv_set_time_of_day(int hour, int minute) {
  fake_rtc_init(0, hour * PBL_SEC_PER_HOUR + minute * PBL_SEC_PER_MIN);
}

PBL_TEST_SETUP(light) {
  s_utc_offset_minutes = 0;
  light_set_location(false, 0, 0);
  prv_set_time_of_day(12, 0);
  pbl_cron_init();
  light_init();
  // An app's color override outlives light_init()
  light_set_system_color();
  light_allow(true);
  s_light_timer = light_test_get_timer();
  backlight_set_intensity(100);
  s_backlight_enabled = true;
  s_backlight_color = 0;
  s_ambient_sensor_enabled = false;
  s_als_raw = 0;
  s_als_read_ret = 0;
  s_als_compensation_gain = 1;
  s_circadian_enabled = false;
  s_circadian = prv_undimmed_default();
  s_transition = BacklightColorTransition_Instant;
  prv_set_schedule(false, 6, 18);
}

PBL_TEST_TEARDOWN(light) {
  s_backlight_brightness = 0;
  s_backlight_enabled = true;
  pbl_cron_deinit();
  fake_work_cleanup();
}

static uint32_t prv_color(const BacklightCircadian *config, const BacklightSunTimes *sun,
                          int minute) {
  return light_circadian_blend(config, sun, minute).color;
}

PBL_TEST(light, scales_getafix_presets_upward) {
  static const struct {
    uint8_t intensity;
    uint8_t scaled;
  } cases[] = {
    {0, 0}, {10, 3}, {25, 7}, {50, 13}, {100, 25},
  };

  for (size_t i = 0; i < PBL_ARRAY_SIZE(cases); i++) {
    s_backlight_intensity = cases[i].intensity;
    light_enable(true);
    pbl_test_assert_eq(s_backlight_brightness, cases[i].scaled);
    light_enable(false);
  }
}

PBL_TEST(light, button_press_and_release) {
  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

PBL_TEST(light, light_enable_interaction) {
  light_enable_interaction();
  check_on_timed_and_consume();
}

PBL_TEST(light, ambient_gate_ignores_screen_compensation) {
  s_ambient_sensor_enabled = true;
  light_set_dark_threshold(150);
  // Dim room behind a black sensor region: compensation scales 100 up to 1200.
  s_als_raw = 100;
  s_als_compensation_gain = 12;

  pbl_test_assert_eq(light_get_ambient_lux(), 1200);
  pbl_test_assert_eq(light_get_ambient_gate_lux(), 100);
  light_enable_interaction();
  check_on_timed_and_consume();
}

PBL_TEST(light, ambient_read_error_is_not_cached_while_lit) {
  fake_rtc_set_ticks(1000);
  light_enable(true);

  // No sample available yet (e.g. the sensor's sampling is suspended)
  s_als_raw = 500;
  s_als_read_ret = -ENODATA;
  pbl_test_assert_eq(light_get_ambient_lux(), 0);

  // The next successful read must not be masked by a cached 0
  s_als_read_ret = 0;
  pbl_test_assert_eq(light_get_ambient_lux(), 500);
  pbl_test_assert_eq(light_get_ambient_gate_lux(), 500);

  light_enable(false);
}

PBL_TEST(light, ambient_gate_blocks_bright_room) {
  s_ambient_sensor_enabled = true;
  light_set_dark_threshold(150);
  s_als_raw = 200;

  light_enable_interaction();
  check_off();
}

PBL_TEST(light, light_enable) {
  light_enable(true);
  check_on();

  light_enable(true);
  check_on();

  light_enable(false);
  check_off();

  light_enable(true);
  check_on();
}

PBL_TEST(light, light_enable_plus_wrist_shake) {
  light_enable(true);
  check_on();

  light_enable_interaction();
  check_on();

  light_enable(false);
  check_off();

  light_enable_interaction();
  check_on_timed_and_consume();
}

PBL_TEST(light, light_enable_plus_button_pressed) {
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

PBL_TEST(light, button_press_during_fading) {
  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume_partial();

  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

PBL_TEST(light, toggle_disabled_while_button_pressed_turns_off_immediately) {
  light_button_pressed();
  check_on();

  light_toggle_enabled();
  pbl_test_assert(!backlight_is_enabled());
  check_off();

  light_button_released();
  check_off();
}

PBL_TEST(light, interaction_during_fading) {
  light_button_pressed();
  check_on();

  light_button_released();
  check_on_timed_and_consume_partial();

  light_enable_interaction();
  check_on_timed_and_consume();
}

PBL_TEST(light, touch_down_and_up) {
  light_touch_down();
  check_on_timed();

  light_touch_up();
  check_on_timed_and_consume();
}

PBL_TEST(light, touch_hold_times_out) {
  // A resting contact (skin, bedding) must not keep the backlight on.
  light_touch_down();
  check_on_timed_and_consume();

  light_touch_up();
  check_off();
}

PBL_TEST(light, touch_move_restarts_timeout) {
  light_touch_down();
  check_on_timed_and_consume_partial();

  light_touch_moved();
  check_on_timed_and_consume();

  light_touch_moved();
  check_on_timed();

  light_touch_up();
  check_on_timed_and_consume();
}

PBL_TEST(light, touch_move_without_down_is_noop) {
  light_touch_moved();
  check_off();
}

PBL_TEST(light, button_held_during_touch_keeps_light_on) {
  light_touch_down();
  light_button_pressed();
  check_on();

  light_touch_up();
  check_on();

  light_button_released();
  check_on_timed_and_consume();
}

PBL_TEST(light, touch_down_is_coalesced) {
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

PBL_TEST(light, touch_up_without_down_is_noop) {
  // A stray liftoff must not underflow the refcount or disturb the off state.
  light_touch_up();
  check_off();

  light_button_pressed();
  check_on();
  light_button_released();
  check_on_timed_and_consume();
}

PBL_TEST(light, touch_hold_released_on_app_teardown) {
  // App teardown must release the hold so the backlight times out, not stick on.
  light_touch_down();
  check_on_timed();

  light_touch_up();
  light_reset_user_controlled_by_task(PebbleTask_App);

  check_on_timed_and_consume();
}

PBL_TEST(light, touch_lit_period_is_tracked) {
  pbl_test_assert(!light_is_lit_by_touch());

  light_touch_down();
  pbl_test_assert(light_is_lit_by_touch());
  light_touch_up();
  pbl_test_assert(light_is_lit_by_touch());

  // A deliberate wake takes the lit period over from touch.
  light_enable_interaction();
  pbl_test_assert(!light_is_lit_by_touch());

  light_touch_down();
  light_touch_up();
  pbl_test_assert(light_is_lit_by_touch());

  light_button_pressed();
  pbl_test_assert(!light_is_lit_by_touch());
  light_button_released();
  check_on_timed_and_consume();

  pbl_test_assert(!light_is_lit_by_touch());
}

PBL_TEST(light, day_night_disabled_uses_default_color) {
  prv_set_time_of_day(23, 0);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 0);
}

PBL_TEST(light, day_night_picks_color_from_schedule) {
  prv_set_schedule(true, 6, 18);

  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);
  light_enable(false);

  prv_set_time_of_day(23, 0);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_night_color);
  light_enable(false);

  prv_set_time_of_day(5, 59);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_night_color);
  light_enable(false);

  prv_set_time_of_day(6, 0);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);
}

PBL_TEST(light, day_night_schedule_wraps_midnight) {
  prv_set_schedule(true, 22, 4);

  prv_set_time_of_day(2, 0);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);
  light_enable(false);

  prv_set_time_of_day(12, 0);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_night_color);
}

PBL_TEST(light, day_night_equal_times_disable_schedule) {
  prv_set_schedule(true, 6, 6);

  prv_set_time_of_day(23, 0);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 0);
}

PBL_TEST(light, day_night_schedules_cron_jobs) {
  prv_set_schedule(true, 6, 18);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 2);

  prv_set_schedule(false, 6, 18);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 0);
}

PBL_TEST(light, day_night_cron_retints_lit_backlight) {
  prv_set_schedule(true, 6, 18);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);

  prv_set_time_of_day(18, 0);
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_backlight_color, s_night_color);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 2);

  fake_rtc_init(0, PBL_SEC_PER_DAY + 6 * PBL_SEC_PER_HOUR);
  pbl_cron_wakeup();
  pbl_test_assert_eq(s_backlight_color, s_day_color);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 2);
}

PBL_TEST(light, day_night_clock_change_retints_lit_backlight) {
  prv_set_schedule(true, 6, 18);
  light_enable(true);
  pbl_test_assert_eq(s_backlight_color, s_day_color);

  prv_set_time_of_day(23, 0);
  light_handle_clock_change();
  pbl_test_assert_eq(s_backlight_color, s_night_color);
}

static uint32_t prv_color_at(int hour, int minute) {
  prv_set_time_of_day(hour, minute);
  light_handle_clock_change();
  return s_backlight_color;
}

PBL_TEST(light, gradual_transition_blends_around_night_hours) {
  s_transition = BacklightColorTransition_Gradual;
  prv_set_schedule(true, 6, 18);
  light_enable(true);

  // Half way between warm white (0xFFBFA2) and red on each boundary
  pbl_test_assert_eq(prv_color_at(17, 30), s_day_color);
  pbl_test_assert_eq(prv_color_at(18, 0), 0xFF5F51);
  pbl_test_assert_eq(prv_color_at(18, 30), s_night_color);
  pbl_test_assert_eq(prv_color_at(0, 0), s_night_color);
  pbl_test_assert_eq(prv_color_at(6, 0), 0xFF5F51);
  pbl_test_assert_eq(prv_color_at(6, 30), s_day_color);
  pbl_test_assert_eq(pbl_cron_get_job_count(), 0);
}

PBL_TEST(light, gradual_transition_handles_night_hours_inside_the_day) {
  s_transition = BacklightColorTransition_Gradual;
  prv_set_schedule(true, 18, 6);
  light_enable(true);

  pbl_test_assert_eq(prv_color_at(12, 0), s_night_color);
  pbl_test_assert_eq(prv_color_at(0, 0), s_day_color);
}

PBL_TEST(light, sun_transition_follows_the_location) {
  s_transition = BacklightColorTransition_Sun;
  prv_set_schedule(true, 6, 18);
  light_enable(true);

  // On the equator at Greenwich, UTC noon is day and midnight is night
  light_set_location(true, 0, 0);
  pbl_test_assert_eq(prv_color_at(12, 0), s_day_color);
  pbl_test_assert_eq(prv_color_at(0, 0), s_night_color);

  // Half way around the world it is the other way about
  light_set_location(true, 0, 18000);
  pbl_test_assert_eq(prv_color_at(12, 0), s_night_color);
  pbl_test_assert_eq(prv_color_at(0, 0), s_day_color);

  // The north pole is dark all day in January
  light_set_location(true, 9000, 0);
  pbl_test_assert_eq(prv_color_at(12, 0), s_night_color);
}

PBL_TEST(light, sun_transition_without_location_uses_night_hours) {
  s_transition = BacklightColorTransition_Sun;
  prv_set_schedule(true, 6, 18);
  light_enable(true);

  pbl_test_assert(!light_has_location());
  pbl_test_assert_eq(prv_color_at(12, 0), s_day_color);
  pbl_test_assert_eq(prv_color_at(23, 0), s_night_color);
}

PBL_TEST(light, gradual_transition_leaves_app_color_alone) {
  s_transition = BacklightColorTransition_Gradual;
  prv_set_schedule(true, 6, 18);
  light_enable(true);
  light_set_color_rgb888(BACKLIGHT_COLOR_BLUE);

  pbl_test_assert_eq(prv_color_at(23, 0), BACKLIGHT_COLOR_BLUE);
}

PBL_TEST(light, circadian_blends_continuously_between_keyframes) {
  s_circadian_enabled = true;
  prv_set_schedule(false, 6, 18);
  light_enable(true);

  pbl_test_assert_eq(prv_color_at(12, 0), BACKLIGHT_COLOR_WHITE);
  pbl_test_assert_eq(prv_color_at(18, 0), BACKLIGHT_COLOR_WARM_WHITE);
  // Two fifths of the way from sunset's warm white to the orange of 23:00
  pbl_test_assert_eq(prv_color_at(20, 0), 0xFFA662);
  pbl_test_assert(prv_color_at(20, 30) != prv_color_at(20, 0));
  // Orange holds from 23:00 across midnight until dawn
  pbl_test_assert_eq(prv_color_at(23, 0), 0xFF7F00);
  pbl_test_assert_eq(prv_color_at(2, 0), 0xFF7F00);
}

PBL_TEST(light, circadian_solar_keyframes_follow_the_location) {
  s_circadian_enabled = true;
  prv_set_schedule(false, 6, 18);
  light_enable(true);
  pbl_test_assert_eq(prv_color_at(0, 0), 0xFF7F00);

  // Half way around the world solar noon is at midnight UTC
  light_set_location(true, 0, 18000);
  const uint32_t color = prv_color_at(0, 0);
  pbl_test_assert((color & 0xFF) > 0x90);
  pbl_test_assert(((color >> 8) & 0xFF) > 0xA0);
}

PBL_TEST(light, circadian_keyframes_may_be_unordered_or_alone) {
  const BacklightSunTimes sun = {};
  BacklightCircadian config = {
    .count = 2,
    .keyframes = {
      {.anchor = BacklightAnchor_Time, .minute = 18 * 60, .color = 0x000000},
      {.anchor = BacklightAnchor_Time, .minute = 6 * 60, .color = 0x0000C8}
    },
  };
  pbl_test_assert_eq(prv_color(&config, &sun, 12 * 60), 0x000064);
  pbl_test_assert_eq(prv_color(&config, &sun, 0), 0x000064);
  pbl_test_assert_eq(prv_color(&config, &sun, 6 * 60), 0x0000C8);

  config.count = 1;
  pbl_test_assert_eq(prv_color(&config, &sun, 0), 0x000000);
}

PBL_TEST(light, solar_half_day_matches_london_in_june) {
  int half = 0;
  const int noon = pbl_solar_noon_utc_minute(-13, 172);
  pbl_test_assert(pbl_solar_half_day(5151, -13, 172, -953, &half));
  // Sunrise 03:43 and sunset 20:21 UTC
  pbl_test_assert(abs(noon - half - (3 * 60 + 43)) <= 5);
  pbl_test_assert(abs(noon + half - (20 * 60 + 21)) <= 5);
}

PBL_TEST(light, circadian_keeps_sunset_without_a_dark_twilight) {
  s_circadian_enabled = true;
  s_circadian = (BacklightCircadian){
    .count = 2,
    .keyframes = {
      {.anchor = BacklightAnchor_Sunrise, .color = 0x0000FF},
      {.anchor = BacklightAnchor_Sunset, .color = 0xFF0000}
    },
  };
  prv_set_schedule(false, 6, 18);
  light_enable(true);
  // At 64N the June sun sets, but it stays twilight all night
  light_set_location(true, 6400, 0);
  fake_rtc_init(0, 171 * PBL_SEC_PER_DAY + 18 * PBL_SEC_PER_HOUR);
  light_handle_clock_change();

  // The night hours would have made 18:00 all red; the real sunset is hours later
  pbl_test_assert((s_backlight_color & 0xFF) > 0x20);
}

PBL_TEST(light, default_keyframes_only_warm_after_a_late_sunset) {
  const BacklightCircadian config = prv_undimmed_default();
  // Midsummer in Edinburgh, on local time
  const BacklightSunTimes sun = {
    .minute = {
      [BacklightAnchor_Dawn] = 3 * 60 + 30,
      [BacklightAnchor_Sunrise] = 4 * 60 + 30,
      [BacklightAnchor_Noon] = 13 * 60 + 15,
      [BacklightAnchor_Sunset] = 22 * 60 + 3,
      [BacklightAnchor_Dusk] = 23 * 60
    }
  };
  uint32_t green = 0xFF;
  for (int minute = 22 * 60 + 3; minute <= 23 * 60; minute++) {
    const uint32_t next = (prv_color(&config, &sun, minute) >> 8) & 0xFF;
    pbl_test_assert(next <= green);
    green = next;
  }
  pbl_test_assert_eq(green, 0x7F);
}

//! Far north in June: the sun sets late in the evening or after midnight, and it never gets darker
//! than twilight
static BacklightSunTimes prv_sun_setting_at(int sunset) {
  return (BacklightSunTimes){
    .minute = {
      [BacklightAnchor_Dawn] = 1 * 60 + 28,
      [BacklightAnchor_Sunrise] = 3 * 60,
      [BacklightAnchor_Noon] = 13 * 60 + 28,
      [BacklightAnchor_Sunset] = sunset % PBL_MIN_PER_DAY,
      [BacklightAnchor_Dusk] = 1 * 60 + 28
    }
  };
}

PBL_TEST(light, circadian_late_sunset_stays_before_a_night_time) {
  const BacklightCircadian config = prv_undimmed_default();
  const int sunsets[] = {23 * 60 + 40, 24 * 60 + 3, 24 * 60 + 20};
  for (int i = 0; i < 3; i++) {
    const BacklightSunTimes sun = prv_sun_setting_at(sunsets[i]);
    pbl_test_assert_eq(prv_color(&config, &sun, 21 * 60), BACKLIGHT_COLOR_WARM_WHITE);
    for (int minute = 23 * 60; minute <= 25 * 60; minute += 10) {
      pbl_test_assert_eq(prv_color(&config, &sun, minute % PBL_MIN_PER_DAY), 0xFF7F00);
    }
  }
}

PBL_TEST(light, circadian_color_does_not_jump_as_sunset_moves_past_midnight) {
  const BacklightCircadian config = prv_undimmed_default();
  for (int sunset = 21 * 60; sunset < 25 * 60; sunset++) {
    const BacklightSunTimes today = prv_sun_setting_at(sunset);
    const BacklightSunTimes tomorrow = prv_sun_setting_at(sunset + 1);
    for (int minute = 0; minute < PBL_MIN_PER_DAY; minute++) {
      const int before = (prv_color(&config, &today, minute) >> 8) & 0xFF;
      const int after = (prv_color(&config, &tomorrow, minute) >> 8) & 0xFF;
      pbl_test_assert(abs(after - before) <= 2);
    }
  }
}

PBL_TEST(light, circadian_sunrise_passes_a_set_wake_time_freely) {
  const BacklightCircadian config = {
    .count = 2,
    .keyframes = {
      {.anchor = BacklightAnchor_Sunrise, .color = 0x0000FF},
      {.anchor = BacklightAnchor_Time, .minute = 7 * 60, .color = 0xFF0000}
    },
  };
  BacklightSunTimes sun = prv_sun_setting_at(22 * 60);
  sun.minute[BacklightAnchor_Sunrise] = 8 * 60;
  pbl_test_assert_eq(prv_color(&config, &sun, 8 * 60), 0x0000FF);
}

PBL_TEST(light, circadian_has_no_jump_into_the_midnight_sun) {
  s_circadian_enabled = true;
  prv_set_schedule(false, 7, 19);
  light_enable(true);
  // 70N 22W, where the sun stops setting in mid May
  light_set_location(true, 7000, -2200);
  uint32_t previous = 0;
  for (int day = 100; day < 171; day++) {
    fake_rtc_init(0, day * PBL_SEC_PER_DAY + 22 * PBL_SEC_PER_HOUR);
    light_handle_clock_change();
    const int green = (s_backlight_color >> 8) & 0xFF;
    if (day > 100) {
      pbl_test_assert(abs(green - (int)previous) <= 8);
    }
    previous = green;
  }
}

PBL_TEST(light, circadian_keyframe_minutes_are_where_the_color_is_reached) {
  const BacklightCircadian config = prv_undimmed_with_sunrise();
  const BacklightSunTimes sun = prv_sun_setting_at(23 * 60 + 40);

  // Sunset is pulled two hours ahead of the 23:00 orange
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 2), 21 * 60);
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 3), 23 * 60);
  // Sunrise waits for two hours after waking
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 4), 9 * 60);
}

PBL_TEST(light, circadian_blend_names_the_keyframes_either_side) {
  const BacklightCircadian config = prv_undimmed_default();
  const BacklightSunTimes sun = prv_sun_setting_at(21 * 60);

  const BacklightBlend blend = light_circadian_blend(&config, &sun, 22 * 60);
  pbl_test_assert_eq(blend.from, 2);
  pbl_test_assert_eq(blend.to, 3);
  pbl_test_assert_eq(blend.percent, 50);
}

PBL_TEST(light, circadian_sun_waits_for_the_wearer_to_wake) {
  const BacklightCircadian config = prv_undimmed_with_sunrise();
  const BacklightSunTimes sun = prv_sun_setting_at(21 * 60);

  // Sunrise at 03:00 leaves the light orange until 07:00
  pbl_test_assert_eq(prv_color(&config, &sun, 4 * 60 + 45), 0xFF7F00);
  pbl_test_assert_eq(prv_color(&config, &sun, 7 * 60), 0xFF7F00);
  pbl_test_assert_eq(prv_color(&config, &sun, 9 * 60), BACKLIGHT_COLOR_WARM_WHITE);
}

PBL_TEST(light, circadian_keyframes_dim_the_color) {
  const BacklightCircadian config = BACKLIGHT_CIRCADIAN_DEFAULT;
  const BacklightSunTimes sun = prv_sun_setting_at(21 * 60);

  const BacklightBlend night = light_circadian_blend(&config, &sun, 2 * 60);
  pbl_test_assert_eq(night.brightness, 50);
  pbl_test_assert_eq(night.color, 0x7F3F00);
  // Half way from sunset to a dimmer bedtime
  pbl_test_assert_eq(light_circadian_blend(&config, &sun, 22 * 60).brightness, 63);
}

static void prv_assert_sun(int anchor, int minute, int tolerance) {
  const BacklightSunTimes sun = light_get_sun_times();
  pbl_test_assert(abs(sun.minute[anchor] - minute) <= tolerance);
}

PBL_TEST(light, sun_times_without_a_location_come_from_the_night_hours) {
  prv_set_schedule(false, 6, 18);
  prv_assert_sun(BacklightAnchor_Dawn, 5 * 60 + 30, 0);
  prv_assert_sun(BacklightAnchor_Sunrise, 6 * 60, 0);
  prv_assert_sun(BacklightAnchor_Noon, 12 * 60, 0);
  prv_assert_sun(BacklightAnchor_Sunset, 18 * 60, 0);
  prv_assert_sun(BacklightAnchor_Dusk, 18 * 60 + 30, 0);
}

PBL_TEST(light, sun_times_for_london_in_june_are_on_local_time) {
  light_set_location(true, 5151, -13);
  s_utc_offset_minutes = 60;
  fake_rtc_init(0, 171 * PBL_SEC_PER_DAY + 10 * PBL_SEC_PER_HOUR + 37 * PBL_SEC_PER_MIN);

  prv_assert_sun(BacklightAnchor_Dawn, 3 * 60 + 55, 8);
  prv_assert_sun(BacklightAnchor_Sunrise, 4 * 60 + 43, 5);
  prv_assert_sun(BacklightAnchor_Noon, 13 * 60 + 2, 3);
  prv_assert_sun(BacklightAnchor_Sunset, 21 * 60 + 21, 5);
  prv_assert_sun(BacklightAnchor_Dusk, 22 * 60 + 9, 8);
}

PBL_TEST(light, sun_times_collapse_in_polar_night_and_midnight_sun) {
  light_set_location(true, 8000, 0);
  // Midwinter: the sun never rises
  fake_rtc_init(0, 354 * PBL_SEC_PER_DAY);
  BacklightSunTimes sun = light_get_sun_times();
  pbl_test_assert_eq(sun.minute[BacklightAnchor_Sunrise], sun.minute[BacklightAnchor_Noon]);
  pbl_test_assert_eq(sun.minute[BacklightAnchor_Sunset], sun.minute[BacklightAnchor_Noon]);

  // Midsummer: it never sets, so the day is twelve hours either side of noon
  fake_rtc_init(0, 171 * PBL_SEC_PER_DAY);
  sun = light_get_sun_times();
  const int midnight = (sun.minute[BacklightAnchor_Noon] + 12 * 60) % PBL_MIN_PER_DAY;
  pbl_test_assert_eq(sun.minute[BacklightAnchor_Sunrise], midnight);
  pbl_test_assert_eq(sun.minute[BacklightAnchor_Sunset], midnight);
}

PBL_TEST(light, circadian_sleep_limits_are_exact) {
  BacklightCircadian config = prv_undimmed_with_sunrise();
  const BacklightSunTimes sun = prv_sun_setting_at(21 * 60);
  const int noon = sun.minute[BacklightAnchor_Noon];

  // Dawn may come as early as waking, sunrise two hours after it
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 0), 7 * 60);
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 4), 9 * 60);

  // A waking close to noon pushes sunrise back, and a bedtime close to it holds sunset at noon
  config.bed_minute = noon + 30;
  config.wake_minute = noon - 30;
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 4), noon + 90);
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 2), noon);

  config.keyframes[0].anchor = BacklightAnchor_Wake;
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 0), config.wake_minute);
}

PBL_TEST(light, circadian_keyframes_at_one_time_and_percent_rounding) {
  const BacklightSunTimes sun = {};
  BacklightCircadian config = {
    .count = 2,
    .keyframes = {
      {.anchor = BacklightAnchor_Time, .minute = 600, .color = 0x0000FF},
      {.anchor = BacklightAnchor_Time, .minute = 600, .color = 0xFF0000}
    },
  };
  // The first of two keyframes at one time wins
  const BacklightBlend tie = light_circadian_blend(&config, &sun, 600);
  pbl_test_assert_eq(tie.from, 0);
  pbl_test_assert_eq(tie.to, 0);

  config.keyframes[0].minute = 0;
  config.keyframes[1].minute = 1000;
  pbl_test_assert_eq(light_circadian_blend(&config, &sun, 999).percent, 99);
}

//! The most any color channel moves in ten minutes, over the whole day
static int prv_largest_step(const BacklightCircadian *config, const BacklightSunTimes *sun) {
  int largest = 0;
  for (int minute = 0; minute < PBL_MIN_PER_DAY; minute += 10) {
    const uint32_t from = prv_color(config, sun, minute);
    const uint32_t to = prv_color(config, sun, light_minute_of_day(minute + 10));
    for (int shift = 0; shift <= 16; shift += 8) {
      largest = PBL_MAX(largest, abs((int)((to >> shift) & 0xFF) - (int)((from >> shift) & 0xFF)));
    }
  }
  return largest;
}

PBL_TEST(light, default_circadian_changes_slowly_all_day) {
  const BacklightCircadian config = BACKLIGHT_CIRCADIAN_DEFAULT;
  // Winter, then a summer sunset close to bedtime
  const int sunsets[] = {16 * 60, 22 * 60 + 30};
  const int sunrises[] = {8 * 60, 4 * 60};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(sunsets); i++) {
    const int noon = (sunrises[i] + sunsets[i]) / 2;
    BacklightSunTimes sun = {};
    sun.minute[BacklightAnchor_Dawn] = sunrises[i] - 30;
    sun.minute[BacklightAnchor_Sunrise] = sunrises[i];
    sun.minute[BacklightAnchor_Noon] = noon;
    sun.minute[BacklightAnchor_Sunset] = sunsets[i];
    sun.minute[BacklightAnchor_Dusk] = sunsets[i] + 30;
    // A full channel spread over two hours or more
    pbl_test_assert(prv_largest_step(&config, &sun) <= 0xFF * 10 / PBL_SEC_PER_MIN / 2);
  }
}

PBL_TEST(light, default_circadian_brightness_moves_all_waking_day) {
  const BacklightCircadian config = BACKLIGHT_CIRCADIAN_DEFAULT;
  // Dawn to bedtime, in order: no two neighbours may share a level
  for (int i = 1; i < config.count; i++) {
    pbl_test_assert(config.keyframes[i].dim != config.keyframes[i - 1].dim);
  }
}

PBL_TEST(light, circadian_fixed_transition_ends_at_the_keyframe) {
  BacklightCircadian config = {
    .count = 2,
    .transition_minutes = 30,
    .keyframes = {
      {.minute = 0, .color = 0x000000},
      {.minute = 600, .color = 0x0000FF},
    },
  };
  const BacklightSunTimes sun = {};
  pbl_test_assert_eq(prv_color(&config, &sun, 570), 0x000000);
  pbl_test_assert_eq(light_circadian_blend(&config, &sun, 300).percent, 0);
  pbl_test_assert_eq(light_circadian_blend(&config, &sun, 585).percent, 50);
  pbl_test_assert_eq(prv_color(&config, &sun, 600), 0x0000FF);
  // The change back crosses midnight
  pbl_test_assert_eq(prv_color(&config, &sun, PBL_MIN_PER_DAY - 30), 0x0000FF);
  pbl_test_assert_eq(light_circadian_blend(&config, &sun, PBL_MIN_PER_DAY - 15).percent, 50);
  // A transition longer than the gap fills the gap
  config.keyframes[1].minute = 20;
  pbl_test_assert_eq(light_circadian_blend(&config, &sun, 10).percent, 50);
}

PBL_TEST(light, circadian_late_riser_still_gets_a_slow_morning) {
  BacklightCircadian config = prv_undimmed_default();
  const BacklightSunTimes sun = prv_sun_setting_at(21 * 60);
  const int noon = sun.minute[BacklightAnchor_Noon];

  config.wake_minute = noon - BACKLIGHT_CIRCADIAN_SLEEP_CLEARANCE;
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 1), noon);
  config.wake_minute = noon - 60;
  pbl_test_assert_eq(light_circadian_keyframe_minute(&config, &sun, 1), noon + 60);
  pbl_test_assert_eq(light_circadian_keyframe_shift(&config, &sun, 1), 60);
}

PBL_TEST(light, circadian_keyframe_shift_says_which_way_the_sun_was_moved) {
  BacklightCircadian config = prv_undimmed_default();
  const BacklightSunTimes sun = prv_sun_setting_at(23 * 60 + 40);

  // Dawn at 01:28 waits for 07:00; the 23:40 sunset comes forward to 21:00
  pbl_test_assert_eq(light_circadian_keyframe_shift(&config, &sun, 0), 7 * 60 - (60 + 28));
  pbl_test_assert_eq(light_circadian_keyframe_shift(&config, &sun, 1), 0);
  pbl_test_assert_eq(light_circadian_keyframe_shift(&config, &sun, 2), -(2 * 60 + 40));
  pbl_test_assert_eq(light_circadian_keyframe_shift(&config, &sun, 3), 0);
  config.keyframes[0].anchor = BacklightAnchor_Time;
  pbl_test_assert_eq(light_circadian_keyframe_shift(&config, &sun, 0), 0);
}
