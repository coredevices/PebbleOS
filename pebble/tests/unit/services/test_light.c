/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/cron/cron.h>
#include <pbl/drivers/als.h>
#include <pbl/drivers/backlight.h>
#include <pbl/kernel/assert.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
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

static BacklightColorTransition s_transition;

BacklightColorTransition backlight_get_color_transition(void) {
  return s_transition;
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
  s_transition = BacklightColorTransition_Instant;
  prv_set_schedule(false, 6, 18);
}

PBL_TEST_TEARDOWN(light) {
  s_backlight_brightness = 0;
  s_backlight_enabled = true;
  pbl_cron_deinit();
  fake_work_cleanup();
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
