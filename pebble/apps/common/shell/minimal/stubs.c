/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/process_management/app_install_types.h>
#include <pebble/shell/normal/app_idle_timeout.h>
#include <pebble/shell/prefs.h>
#include <resource/resource_ids.auto.h>

void app_idle_timeout_refresh(void) {
}

void app_idle_timeout_stop(void) {
}

void app_idle_timeout_touch_down(void) {
}

void app_idle_timeout_touch_up(void) {
}

AppInstallId worker_preferences_get_default_worker(void) {
  return INSTALL_ID_INVALID;
}

bool shell_prefs_is_timezone_source_manual(void) {
  return false;
}

void shell_prefs_set_timezone_source_manual(bool manual) {
}

int16_t shell_prefs_get_automatic_timezone_id(void) {
  return -1;
}

void shell_prefs_set_automatic_timezone_id(int16_t timezone_id) {
}

BacklightBehaviour backlight_get_behaviour(void) {
  return BacklightBehaviour_On;
}

bool backlight_is_enabled(void) {
  return true;
}

bool backlight_is_ambient_sensor_enabled(void) {
  return false;
}

bool backlight_is_motion_enabled(void) {
  return false;
}

BacklightTouchWake backlight_get_touch_wake(void) {
  return BacklightTouchWake_Off;
}

void backlight_set_touch_wake(BacklightTouchWake wake) {
}

uint32_t backlight_get_timeout_ms(void) {
  return DEFAULT_BACKLIGHT_TIMEOUT_MS;
}

uint8_t backlight_get_intensity(void) {
  return 100U;
}

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
uint32_t backlight_get_default_color(void) {
  return CONFIG_SERVICE_LIGHT_BACKLIGHT_DEFAULT_COLOR;
}

void backlight_set_default_color(uint32_t rgb_color) {
}

bool backlight_day_night_color_is_enabled(void) {
  return false;
}

void backlight_day_night_color_set_enabled(bool enabled) {
}

uint32_t backlight_get_night_color(void) {
  return CONFIG_SERVICE_LIGHT_BACKLIGHT_DEFAULT_COLOR;
}

void backlight_set_night_color(uint32_t rgb_color) {
}

uint16_t backlight_get_sunrise_minute(void) {
  return 0;
}

void backlight_set_sunrise_minute(uint16_t minute) {
}

uint16_t backlight_get_sunset_minute(void) {
  return 0;
}

void backlight_set_sunset_minute(uint16_t minute) {
}

BacklightColorTransition backlight_get_color_transition(void) {
  return BacklightColorTransition_Instant;
}

bool backlight_circadian_is_enabled(void) {
  return false;
}

void backlight_circadian_set_enabled(bool enabled) {
}

const BacklightCircadian *backlight_get_circadian(void) {
  static const BacklightCircadian s_circadian = BACKLIGHT_CIRCADIAN_DEFAULT;
  return &s_circadian;
}

void backlight_set_circadian(const BacklightCircadian *config) {
}

void backlight_set_color_transition(BacklightColorTransition transition) {
}
#endif

bool touch_is_globally_enabled(void) {
  return true;
}

void touch_set_globally_enabled(bool enable) {
}

bool touch_navigation_menu_is_enabled(void) {
  return false;
}

void touch_set_navigation_menu_enabled(bool enable) {
}

bool touch_navigation_notifications_is_enabled(void) {
  return false;
}

void touch_set_navigation_notifications_enabled(bool enable) {
}

bool touch_haptics_is_enabled(void) {
  return false;
}

void touch_set_haptics_enabled(bool enable) {
}

bool shell_prefs_get_language_english(void) {
  return true;
}

void shell_prefs_set_language_english(bool english) {
}

ShellLanguage shell_prefs_get_language(void) {
  return ShellLanguageEnglish;
}

uint32_t shell_prefs_get_language_resource_id(void) {
  return RESOURCE_ID_INVALID;
}

void shell_prefs_set_language(ShellLanguage language) {
}

DarkMode shell_prefs_get_dark_mode(void) {
  return DarkModeOff;
}

void shell_prefs_set_dark_mode(DarkMode mode) {
}

void shell_prefs_get_dark_mode_schedule(DarkModeSchedule *schedule_out) {
  if (schedule_out) {
    *schedule_out =
        (DarkModeSchedule){.from_hour = 19, .from_minute = 0, .to_hour = 7, .to_minute = 0};
  }
}

void shell_prefs_set_dark_mode_schedule(const DarkModeSchedule *schedule) {
}

#ifdef CONFIG_ORIENTATION_MANAGER
bool display_orientation_is_left(void) {
  return false;
}

void display_orientation_set_left(bool left) {
}
#endif
