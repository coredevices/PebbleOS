/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dark_mode_updater.h"
#include "prefs_sync.h"

#include <errno.h>

#include <pbl/drivers/als.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/util/units.h>

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/apps/system/toggle/quiet_time.h>
#include <pebble/popups/timeline/peek.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/resource/language_pack.h>
#include <pebble/resource/system_resource.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/language_pack.h>
#include <pebble/services/light.h>
#include <pebble/services/touch/touch.h>
#include <pebble/services/touch/touch_nav_service.h>
#include <pebble/shell/normal/button_lock.h>
#include <pebble/shell/normal/quick_launch.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/prefs_private.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>
#ifdef CONFIG_ORIENTATION_MANAGER
#include <pebble/services/orientation_manager.h>
#endif

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/settings/settings.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <pebble/core/event_loop.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_insights.h>
#include <pebble/services/stationary.h>
#include <pebble/services/tick_timer.h>
#include <pebble/services/timeline/peek.h>

static PBL_MUTEX_DEFINE(s_mutex);

PBL_WIRE_CHANNEL_DEFINE(prefs_chan);

static bool s_clock_24h = false;

#define PREF_KEY_CLOCK_TIMEZONE_SOURCE_IS_MANUAL "timezoneSource"
static bool s_clock_timezone_source_is_manual = false;

#define PREF_KEY_CLOCK_TIME_SOURCE_IS_MANUAL "timeSource"
static bool s_clock_time_source_is_manual = false;

#define PREF_KEY_CLOCK_PHONE_TIMEZONE_ID "automaticTimezoneID"
static int16_t s_clock_phone_timezone_id = -1;

#define PREF_KEY_UNITS_DISTANCE "unitsDistance"
static uint8_t s_units_distance = UnitsDistance_Miles;

#define PREF_KEY_UNITS_WIND "unitsWind"
static uint8_t s_units_wind = UnitsWind_FromDistance;

#define PREF_KEY_UNITS_TEMPERATURE "unitsTemperature"
static uint8_t s_units_temperature = UnitsTemperature_FromDistance;

#define PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED "lightBehaviour"
#define PREF_KEY_BACKLIGHT_ENABLED              "lightEnabled"
static bool s_backlight_enabled = true;
#define PREF_KEY_BACKLIGHT_AMBIENT_SENSOR_ENABLED "lightAmbientSensorEnabled"
static bool s_backlight_ambient_sensor_enabled = true;

#define PREF_KEY_BACKLIGHT_TIMEOUT_MS "lightTimeoutMs"
static uint32_t s_backlight_timeout_ms = DEFAULT_BACKLIGHT_TIMEOUT_MS;
#define PREF_KEY_BACKLIGHT_INTENSITY "lightIntensity"
// Logical 0-100% brightness; the light service scales it to the HW maximum.
#define BACKLIGHT_INTENSITY_MIN     1U
#define BACKLIGHT_INTENSITY_MAX     100U
#define BACKLIGHT_INTENSITY_MEDIUM  25U
#define BACKLIGHT_INTENSITY_DEFAULT BACKLIGHT_INTENSITY_MEDIUM
static uint8_t s_backlight_intensity; // default set in shell_prefs_init()

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
#define BACKLIGHT_COLOR_DEFAULT_SUNRISE_MINUTE (6 * PBL_MIN_PER_HOUR)
#define BACKLIGHT_COLOR_DEFAULT_SUNSET_MINUTE  (18 * PBL_MIN_PER_HOUR)

#define PREF_KEY_BACKLIGHT_COLOR "lightColor"
static uint32_t s_backlight_color = CONFIG_SERVICE_LIGHT_BACKLIGHT_DEFAULT_COLOR;
#define PREF_KEY_BACKLIGHT_COLOR_DAY_NIGHT_ENABLED "lightColorDayNightEnabled"
static bool s_backlight_color_day_night_enabled = false;
#define PREF_KEY_BACKLIGHT_COLOR_NIGHT "lightColorNight"
static uint32_t s_backlight_color_night = CONFIG_SERVICE_LIGHT_BACKLIGHT_DEFAULT_COLOR;
#define PREF_KEY_BACKLIGHT_COLOR_SUNRISE_MINUTE "lightColorSunriseMinute"
static uint16_t s_backlight_color_sunrise_minute = BACKLIGHT_COLOR_DEFAULT_SUNRISE_MINUTE;
#define PREF_KEY_BACKLIGHT_COLOR_SUNSET_MINUTE "lightColorSunsetMinute"
static uint16_t s_backlight_color_sunset_minute = BACKLIGHT_COLOR_DEFAULT_SUNSET_MINUTE;
#endif

#define PREF_KEY_BACKLIGHT_MOTION "lightMotion"
static bool s_backlight_motion_enabled = true;

#define PREF_KEY_BACKLIGHT_TOUCH "lightTouch"
static uint8_t s_backlight_touch_wake = BacklightTouchWake_DoubleTap;

#define PREF_KEY_TOUCH_ENABLED "touchEnabled"
static bool s_touch_enabled = true;

#define PREF_KEY_TOUCH_NAVIGATION_MENU "touchNavMenuEnabled"
static bool s_touch_navigation_menu_enabled = true;

#define PREF_KEY_TOUCH_NAVIGATION_NOTIFICATIONS "touchNavNotifEnabled"
static bool s_touch_navigation_notifications_enabled = true;

#define PREF_KEY_TOUCH_HAPTICS "touchHapticsEnabled"
static bool s_touch_haptics_enabled = true;

#define PREF_KEY_MOTION_SENSITIVITY "motionSensitivity"
static uint8_t s_motion_sensitivity = CONFIG_SERVICE_ACCEL_MANAGER_DEFAULT_SENSITIVITY;

#ifdef CONFIG_DYNAMIC_BACKLIGHT
#define PREF_KEY_BACKLIGHT_DYNAMIC_MODE "lightDynamicMode"
static uint8_t s_backlight_dynamic_mode = BacklightDynamicMode_Standard;

// Removed prefs; the key defines survive only so migration can convert/scrub
// stored values.
#define PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED "lightDynamicIntensity"
#define PREF_KEY_DYNAMIC_BACKLIGHT_MIN_THRESHOLD        "dynBacklightMinThreshold"
#endif

#define PREF_KEY_BACKLIGHT_PRESET "lightPreset"
static uint8_t s_backlight_preset = BacklightPreset_Standard;

// The settings each preset applies; Advanced has no entry since it leaves
// the underlying settings untouched.
typedef struct BacklightPresetSettings {
  bool ambient_sensor_enabled;
#ifdef CONFIG_DYNAMIC_BACKLIGHT
  BacklightDynamicMode dynamic_mode;
#endif
  uint8_t intensity;
  uint32_t timeout_ms;
  bool motion_enabled;
  BacklightTouchWake touch_wake;
} BacklightPresetSettings;

static const BacklightPresetSettings s_backlight_preset_settings[] = {
  [BacklightPreset_MaxBrightness] =
      {
        .ambient_sensor_enabled = true,
#ifdef CONFIG_DYNAMIC_BACKLIGHT
        .dynamic_mode = BacklightDynamicMode_Off,
#endif
        .intensity = BACKLIGHT_INTENSITY_MAX,
        .timeout_ms = 5000,
        .motion_enabled = true,
        .touch_wake = BacklightTouchWake_DoubleTap,
      },
  [BacklightPreset_Standard] =
      {
        .ambient_sensor_enabled = true,
#ifdef CONFIG_DYNAMIC_BACKLIGHT
        .dynamic_mode = BacklightDynamicMode_Standard,
#endif
        .intensity = CONFIG_BACKLIGHT_STANDARD_INTENSITY,
        .timeout_ms = DEFAULT_BACKLIGHT_TIMEOUT_MS,
        .motion_enabled = true,
        .touch_wake = BacklightTouchWake_DoubleTap,
      },
  [BacklightPreset_BatterySaver] = {
    .ambient_sensor_enabled = true,
#ifdef CONFIG_DYNAMIC_BACKLIGHT
    .dynamic_mode = BacklightDynamicMode_Dim,
#endif
    .intensity = CONFIG_BACKLIGHT_BATTERY_SAVER_INTENSITY,
    .timeout_ms = DEFAULT_BACKLIGHT_TIMEOUT_MS,
    .motion_enabled = true,
    .touch_wake = BacklightTouchWake_DoubleTap,
  },
};

#ifdef CONFIG_ORIENTATION_MANAGER
#define PREF_KEY_DISPLAY_ORIENTATION_LEFT_HANDED "displayOrientationLeftHanded"
static bool s_display_orientation_left = false;
#endif

#define PREF_KEY_BACKLIGHT_AMBIENT_THRESHOLD "lightAmbientThreshold"
static uint32_t s_backlight_ambient_threshold = CONFIG_SERVICE_LIGHT_DARK_THRESHOLD;

#define PREF_KEY_STATIONARY "stationaryMode"
static bool s_stationary_mode_enabled = true;

#define PREF_KEY_DEFAULT_WORKER "workerId"
static Uuid s_default_worker = UUID_INVALID_INIT;

// Legacy content size, kept for the phone sync and to seed the notification text size.
#define PREF_KEY_TEXT_STYLE "textStyle"
static uint8_t s_text_style = PreferredContentSizeDefault;

#define PREF_KEY_SYSTEM_TEXT_SIZE "systemTextSize"
static uint8_t s_system_text_size = PreferredContentSizeDefault;
#if !UNITTEST
static_assert(sizeof(PreferredContentSize) == sizeof(s_system_text_size),
              "sizeof(PreferredContentSize) grew, pref needs to be migrated!");
#endif

#define PREF_KEY_LANG_ENGLISH "langEnglish"
static bool s_language_english = false;

#define PREF_KEY_LANGUAGE "language"
static uint8_t s_language = ShellLanguageInstalledPack;

typedef struct QuickLaunchPreference {
  bool enabled;
  Uuid uuid;
} QuickLaunchPreference;

#define PREF_KEY_QUICK_LAUNCH_UP     "qlUp"
#define PREF_KEY_QUICK_LAUNCH_DOWN   "qlDown"
#define PREF_KEY_QUICK_LAUNCH_SELECT "qlSelect"
#define PREF_KEY_QUICK_LAUNCH_BACK   "qlBack"

static QuickLaunchPreference s_quick_launch_up = {
  .enabled = false,
  .uuid = UUID_INVALID_INIT,
};

static QuickLaunchPreference s_quick_launch_down = {
  .enabled = false,
  .uuid = UUID_INVALID_INIT,
};

static QuickLaunchPreference s_quick_launch_select = {
  .enabled = false,
  .uuid = UUID_INVALID_INIT,
};

static QuickLaunchPreference s_quick_launch_back = {
  .enabled = true,
  .uuid = QUIET_TIME_TOGGLE_UUID,
};

#define PREF_KEY_QUICK_LAUNCH_SINGLE_CLICK_UP   "qlSingleClickUp"
#define PREF_KEY_QUICK_LAUNCH_SINGLE_CLICK_DOWN "qlSingleClickDown"
#define PREF_KEY_QUICK_LAUNCH_COMBO_BACK_UP     "qlComboBackUp"
#define PREF_KEY_QUICK_LAUNCH_COMBO_UP_DOWN     "qlComboUpDown"

static QuickLaunchPreference s_quick_launch_single_click_up = {
  .enabled = true,
  .uuid = UUID_HEALTH_DATA_SOURCE,
};

static QuickLaunchPreference s_quick_launch_single_click_down = {
  .enabled = true,
  .uuid = TIMELINE_UUID_INIT,
};

static QuickLaunchPreference s_quick_launch_combo_back_up = {
  .enabled = false,
  .uuid = UUID_INVALID_INIT,
};

static QuickLaunchPreference s_quick_launch_combo_up_down = {
  .enabled = false,
  .uuid = UUID_INVALID_INIT,
};

#define PREF_KEY_QUICK_LAUNCH_SETUP_OPENED "qlSetupOpened"
static uint8_t s_quick_launch_setup_opened = 0;

static Uuid s_default_watchface = UUID_INVALID_INIT;

#define PREF_KEY_WELCOME_VERSION "welcomeVersion"
static uint8_t s_welcome_version = 0;

#define PREF_KEY_ACTIVITY_PREFERENCES "activityPreferences"
static ActivitySettings s_activity_preferences = ACTIVITY_DEFAULT_PREFERENCES;

#define PREF_KEY_ACTIVITY_ACTIVATED_TIMESTAMP "activityActivated"
// Stored on flash as 32 bits, which earlier firmware requires; widened on read.
static uint32_t s_activity_activation_timestamp = 0;

#define PREF_KEY_ACTIVITY_ACTIVATION_DELAY_INSIGHT "activityActivationDelayInsights"
static uint32_t s_activity_activation_delay_insight = 0;

#define PREF_KEY_ACTIVITY_HEALTH_APP_OPENED "activityHealthAppOpened"
static uint8_t s_activity_prefs_health_app_opened = 0;

#define PREF_KEY_ACTIVITY_WORKOUT_APP_OPENED "activityWorkoutAppOpened"
static uint8_t s_activity_prefs_workout_app_opened = 0;

#define PREF_KEY_ACTIVITY_SLEEP_ALGORITHM "activitySleepAlgorithm"
static uint8_t s_activity_sleep_algorithm = ActivitySleepAlgorithm_VanHees;

#define PREF_KEY_ACTIVITY_INSIGHTS_STYLE "activityInsightsStyle"
static uint8_t s_activity_insights_style = ActivityInsightsStyle_Standard;

#define PREF_KEY_ACTIVITY_SUMMARY_MINUTE "activitySummaryMinute"
static uint16_t s_activity_summary_minute = ACTIVITY_DEFAULT_SUMMARY_MINUTE;

#define PREF_KEY_ALARMS_APP_OPENED "alarmsAppOpened"
static uint8_t s_alarms_app_opened = 0;

#define PREF_KEY_ACTIVITY_HRM_PREFERENCES "hrmPreferences"
static ActivityHRMSettings s_activity_hrm_preferences = ACTIVITY_HRM_DEFAULT_PREFERENCES;
#if !UNITTEST
static_assert(sizeof(ActivityHRMSettings) == 3,
              "ActivityHRMSettings changed size; prv_migrate_activity_hrm_prefs() only widens "
              "records whose fields were appended!");
#endif

#define PREF_KEY_ACTIVITY_SPO2_PREFERENCES "spo2Preferences"
static ActivitySpO2Settings s_activity_spo2_preferences = ACTIVITY_SPO2_DEFAULT_PREFERENCES;
#if !UNITTEST
static_assert(sizeof(ActivitySpO2Settings) == 3,
              "ActivitySpO2Settings changed size; prv_migrate_activity_spo2_prefs() only knows "
              "the 1 byte interval-only record!");
#endif

#define PREF_KEY_ACTIVITY_HEART_RATE_PREFERENCES "heartRatePreferences"
static HeartRatePreferences s_activity_hr_preferences = ACTIVITY_HEART_RATE_DEFAULT_PREFERENCES;

#define PREF_KEY_TIMELINE_SETTINGS_OPENED "timelineSettingsOpened"
static uint8_t s_timeline_settings_opened = 0;

#define PREF_KEY_TIMELINE_PEEK_ENABLED "timelineQuickViewEnabled"
static bool s_timeline_peek_enabled = true;

#define PREF_KEY_TIMELINE_PEEK_BEFORE_TIME_M "timelineQuickViewBeforeTimeMin"
static uint16_t s_timeline_peek_before_time_m =
    (TIMELINE_PEEK_DEFAULT_SHOW_BEFORE_TIME_S / PBL_SEC_PER_MIN);

#if TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED
#define PREF_KEY_TIMELINE_PEEK_WATCHFACE_FIT "timelineQuickViewWatchfaceFit"
static uint8_t s_timeline_peek_unsupported_face_mode = TimelinePeekUnsupportedFaceMode_None;
#endif

#define PREF_KEY_COREDUMP_ON_REQUEST         "coredumpOnRequest"
#define PREF_KEY_ACCEL_SHAKE_LOG_INFO        "accelShakeLogInfo"
#define PREF_KEY_VIBE_LOG_INFO               "vibeLogInfo"
#define PREF_KEY_SETTINGS_DBS_COMPACTED_V1   "settingsDbsCompactedV1"
#define PREF_KEY_ALS_THRESHOLD_MIGRATED_V1   "alsThresholdMigratedV1"
#define PREF_KEY_ALS_THRESHOLD_MIGRATED_V2   "alsThresholdMigratedV2"
#define PREF_KEY_SAVER_INTENSITY_MIGRATED_V1 "lightSaverIntensityMigratedV1"
static bool s_coredump_on_request_enabled = false;
static bool s_accel_shake_log_info_enabled = false;
static bool s_vibe_log_info_enabled = false;
static bool s_settings_dbs_compacted_v1 = false;
static bool s_als_threshold_migrated_v1 = false;
static bool s_als_threshold_migrated_v2 = false;
static bool s_saver_intensity_migrated_v1 = false;
#ifdef CONFIG_APP_SCALING
static uint8_t s_legacy_app_render_mode = 1; // Default to scaled mode
#endif

#define PREF_KEY_THEME_HIGHLIGHT_COLOR "themeHighlightColor"

static GColor s_theme_highlight_color = GColorVividCerulean;

#define PREF_KEY_DARK_MODE          "darkMode"
#define PREF_KEY_DARK_MODE_SCHEDULE "darkModeSchedule"

static uint8_t s_dark_mode = DarkModeOff;
#define DEFAULT_DARK_MODE_SCHEDULE {.from_hour = 19, .from_minute = 0, .to_hour = 7, .to_minute = 0}
static DarkModeSchedule s_dark_mode_schedule = DEFAULT_DARK_MODE_SCHEDULE;

#define PREF_KEY_MENU_SCROLL_WRAP_AROUND    "menuScrollWrapAround"
#define PREF_KEY_MENU_SCROLL_VIBE_BEHAVIOR  "menuScrollVibeBehavior"
#define PREF_KEY_MUSIC_SHOW_VOLUME_CONTROLS "musicShowVolumeControls"
#define PREF_KEY_MUSIC_SHOW_PROGRESS_BAR    "musicShowProgressBar"
#define PREF_KEY_MUSIC_SHOW_ALBUM_ART       "musicShowAlbumArt"
#define PREF_KEY_BUTTON_LOCK_HOLD_MS        "buttonLockHoldMs"
#define PREF_KEY_BUTTON_LOCK_COMBO          "buttonLockCombo"
#define PREF_KEY_BUTTON_LOCK_AUTO_MS        "buttonLockAutoMs"
#define PREF_KEY_BUTTON_LOCK_AUTO_PAUSED    "buttonLockAutoPaused"
#define PREF_KEY_BUTTON_LOCK_AUTO_SCOPE     "buttonLockAutoScope"
#define PREF_KEY_BUTTON_LOCK_AUTO_NOT_CHRG  "buttonLockAutoNotCharging"

static bool s_menu_scroll_wrap_around = false;
static MenuScrollVibeBehavior s_menu_scroll_vibe_behavior = MenuScrollNoVibe;
static bool s_music_show_volume_controls = true;
static bool s_music_show_progress_bar = true;
static bool s_music_show_album_art = false;

#define BUTTON_LOCK_HOLD_MS_DEFAULT (2000)

//! How long the button lock's unlock gesture must be held.
static uint32_t s_button_lock_hold_ms = BUTTON_LOCK_HOLD_MS_DEFAULT;
static ButtonLockCombo s_button_lock_combo = ButtonLockComboOff;
//! Idle duration before the button lock engages on its own; 0 disables auto-lock.
static uint32_t s_button_lock_auto_ms = 0;
//! Set by the Quick Launch action to pause auto-lock without losing the duration.
static bool s_button_lock_auto_paused = false;
static ButtonLockAutoScope s_button_lock_auto_scope = ButtonLockAutoScopeBoth;
static bool s_button_lock_auto_not_charging = true;

// ============================================================================================
// Handlers for each pref that validate the new setting and store the new value in our globals.
// This handler will be called when the setting is changed from inside the firmware using one of
// the "set" calls or when a pref is changed via a blob_db insert operation from the mobile
// (after we receive the blob_db update event).
//
// If changing of the setting requires more than just setting a global, this handler is the
// place to perform those other actions.
//
// If the the handler gets passed a invalid new value, set its s_* global to a default value,
// and return false. This will trigger a rewrite of the s_* global to the backing file.
//
// Each of these functions MUST be named using the following pattern because they are called
// programmatically via the PREFS_MACRO macro defined below:
//   static bool prv_set_<static_var_name>(<static_var_type> new_value)
static bool prv_set_s_clock_24h(bool *new_value) {
  if (s_clock_24h != *new_value) {
    s_clock_24h = *new_value;
    // Tick now so watchfaces re-render with the new time format
    tick_timer_notify();
  } else {
    s_clock_24h = *new_value;
  }
  return true;
}

static bool prv_set_s_clock_timezone_source_is_manual(bool *new_value) {
  s_clock_timezone_source_is_manual = *new_value;
  return true;
}

static bool prv_set_s_clock_time_source_is_manual(bool *new_value) {
  s_clock_time_source_is_manual = *new_value;
  return true;
}

static bool prv_set_s_clock_phone_timezone_id(int16_t *new_value) {
  s_clock_phone_timezone_id = *new_value;
  return true;
}

static bool prv_set_s_units_distance(uint8_t *new_unit) {
  if (*new_unit >= UnitsDistanceCount) {
    s_units_distance = UnitsDistance_Miles;
    return false;
  }
  s_units_distance = *new_unit;
  return true;
};

static bool prv_set_s_units_wind(uint8_t *new_unit) {
  if (*new_unit >= UnitsWindCount) {
    s_units_wind = UnitsWind_FromDistance;
    return false;
  }
  s_units_wind = *new_unit;
  return true;
};

static bool prv_set_s_units_temperature(uint8_t *new_unit) {
  if (*new_unit >= UnitsTemperatureCount) {
    s_units_temperature = UnitsTemperature_FromDistance;
    return false;
  }
  s_units_temperature = *new_unit;
  return true;
};

static bool prv_set_s_backlight_enabled(bool *enabled) {
  s_backlight_enabled = *enabled;
  return true;
}

static bool prv_set_s_backlight_ambient_sensor_enabled(bool *enabled) {
  s_backlight_ambient_sensor_enabled = *enabled;
  return true;
}

static bool prv_set_s_backlight_timeout_ms(uint32_t *timeout_ms) {
  if (*timeout_ms > 0) {
    s_backlight_timeout_ms = *timeout_ms;
    return true;
  }
  s_backlight_timeout_ms = DEFAULT_BACKLIGHT_TIMEOUT_MS;
  return false;
}

static bool prv_backlight_intensity_is_valid(uint8_t intensity) {
  return intensity >= BACKLIGHT_INTENSITY_MIN && intensity <= BACKLIGHT_INTENSITY_MAX;
}

static bool prv_set_s_backlight_intensity(uint8_t *intensity) {
  // Reject out-of-range values
  if (!prv_backlight_intensity_is_valid(*intensity)) {
    s_backlight_intensity = BACKLIGHT_INTENSITY_DEFAULT;
    return false;
  }
  s_backlight_intensity = *intensity;
  return true;
}

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
static bool prv_set_s_backlight_color(uint32_t *rgb_color) {
  // Mask to packed 0x00RRGGBB; ignore any junk in the top byte.
  s_backlight_color = *rgb_color & 0x00FFFFFFU;
  light_handle_color_prefs_changed();
  return true;
}

static bool prv_set_s_backlight_color_day_night_enabled(bool *enabled) {
  s_backlight_color_day_night_enabled = *enabled;
  light_handle_color_prefs_changed();
  return true;
}

static bool prv_set_s_backlight_color_night(uint32_t *rgb_color) {
  s_backlight_color_night = *rgb_color & 0x00FFFFFFU;
  light_handle_color_prefs_changed();
  return true;
}

static bool prv_set_s_backlight_color_sunrise_minute(uint16_t *minute) {
  const bool valid = *minute < PBL_MIN_PER_DAY;
  s_backlight_color_sunrise_minute = valid ? *minute : BACKLIGHT_COLOR_DEFAULT_SUNRISE_MINUTE;
  light_handle_color_prefs_changed();
  return valid;
}

static bool prv_set_s_backlight_color_sunset_minute(uint16_t *minute) {
  const bool valid = *minute < PBL_MIN_PER_DAY;
  s_backlight_color_sunset_minute = valid ? *minute : BACKLIGHT_COLOR_DEFAULT_SUNSET_MINUTE;
  light_handle_color_prefs_changed();
  return valid;
}
#endif

static bool prv_set_s_backlight_motion_enabled(bool *enabled) {
  s_backlight_motion_enabled = *enabled;
  accel_manager_set_motion_backlight_enabled(*enabled);
  return true;
}

static bool prv_set_s_backlight_touch_wake(uint8_t *wake) {
  const bool valid = *wake == BacklightTouchWake_Off || *wake == BacklightTouchWake_DoubleTap ||
                     *wake == BacklightTouchWake_Tap;
  s_backlight_touch_wake = valid ? *wake : BacklightTouchWake_DoubleTap;
#ifdef CONFIG_TOUCH
  touch_set_backlight_enabled(s_backlight_touch_wake != BacklightTouchWake_Off);
#endif
  return valid;
}

#ifdef CONFIG_TOUCH
// System touch navigation is active only while BOTH prefs are on: the master
// "Touch" switch (the global touch kill, PREF_KEY_TOUCH_ENABLED) and the
// "Touch Navigation" sub-pref. The enable/disable transaction (twin
// subscriptions + permanent sensor hold) keys on the conjunction. Third-party
// apps that explicitly opted in follow the master pref alone.
static bool prv_touch_navigation_effective(void) {
  return s_touch_enabled && s_touch_navigation_menu_enabled;
}
#endif

static bool prv_set_s_touch_enabled(bool *enabled) {
#ifdef CONFIG_TOUCH
  const bool was_effective = prv_touch_navigation_effective();
  const bool was_on = s_touch_enabled;
#endif
  s_touch_enabled = *enabled;
#ifdef CONFIG_TOUCH
  // While the button lock holds touch disabled, only update the persisted pref (e.g. on a
  // phone-side write); unlocking restores the touch service from it.
  if (!button_lock_is_locked()) {
    touch_service_set_globally_enabled(*enabled);
  }
  if (prv_touch_navigation_effective() != was_effective) {
    touch_nav_set_enabled(prv_touch_navigation_effective());
  } else if (was_on != *enabled) {
    // Effective system nav unchanged (sub-pref off), but an opted-in running app follows the
    // master "Touch" pref alone: re-evaluate its twin.
    touch_nav_master_changed();
  }
#endif
  return true;
}

static bool prv_set_s_touch_haptics_enabled(bool *enabled) {
  s_touch_haptics_enabled = *enabled;
  return true;
}

static bool prv_set_s_touch_navigation_menu_enabled(bool *enabled) {
#ifdef CONFIG_TOUCH
  const bool was_effective = prv_touch_navigation_effective();
#endif
  s_touch_navigation_menu_enabled = *enabled;
#ifdef CONFIG_TOUCH
  if (prv_touch_navigation_effective() != was_effective) {
    touch_nav_set_enabled(prv_touch_navigation_effective());
  }
#endif
  return true;
}

static bool prv_set_s_touch_navigation_notifications_enabled(bool *enabled) {
  s_touch_navigation_notifications_enabled = *enabled;
  return true;
}

#ifdef CONFIG_DYNAMIC_BACKLIGHT
static bool prv_set_s_backlight_dynamic_mode(uint8_t *mode) {
  if (*mode >= BacklightDynamicModeCount) {
    s_backlight_dynamic_mode = BacklightDynamicMode_Standard;
    return false;
  }
  s_backlight_dynamic_mode = *mode;
  return true;
}
#endif

static bool prv_set_s_backlight_preset(uint8_t *preset) {
  if (*preset >= BacklightPresetCount) {
    s_backlight_preset = BacklightPreset_Advanced;
    return false;
  }
  s_backlight_preset = *preset;
  return true;
}

static bool prv_set_s_motion_sensitivity(uint8_t *sensitivity) {
  // Clamp sensitivity to 0-100 range
  if (*sensitivity > 100) {
    s_motion_sensitivity = 100; // Reset to default if invalid
    return false;
  }
  s_motion_sensitivity = *sensitivity;

// Update accelerometer sensitivity in accel_manager
// This applies the setting to the hardware
#ifdef CONFIG_ACCEL_SENSITIVITY
  accel_manager_update_sensitivity(*sensitivity);
#endif

  return true;
}

static bool prv_set_s_backlight_ambient_threshold(uint32_t *threshold) {
  // Validate and constrain the threshold
  if (*threshold > PBL_ALS_LEVEL_MAX) {
    s_backlight_ambient_threshold = PBL_ALS_LEVEL_MAX;
    return false;
  }
  if (*threshold < 1) {
    s_backlight_ambient_threshold = 1;
    return false;
  }
  s_backlight_ambient_threshold = *threshold;
  light_set_dark_threshold(*threshold);
  return true;
}

#ifdef CONFIG_ORIENTATION_MANAGER
static bool prv_set_s_display_orientation_left(bool *left) {
  s_display_orientation_left = *left;
  orientation_handle_prefs_changed();
  return true;
}
#endif

static bool prv_set_s_stationary_mode_enabled(bool *enabled) {
  s_stationary_mode_enabled = *enabled;
  stationary_handle_prefs_changed();
  return true;
}

static bool prv_set_s_default_worker(Uuid *uuid) {
  s_default_worker = *uuid;
  return true;
}

static bool prv_set_s_text_style(uint8_t *style) {
  s_text_style = *style;
  return true;
}

static bool prv_set_s_system_text_size(uint8_t *size) {
  s_system_text_size = *size;
  return true;
}

static bool prv_set_s_language_english(bool *english) {
  s_language_english = *english;
  language_pack_enable(!s_language_english);
  system_resource_language_changed();
  return true;
}

static void prv_pref_store(const char *key, const void *value, size_t val_len);

static bool prv_set_s_language(uint8_t *language) {
  if (*language >= ShellLanguageCount) {
    s_language = ShellLanguageInstalledPack;
    return false;
  }

  s_language = *language;
  // Skip the English pref's handler: it would remap the previous pack and invalidate the fonts
  // a second time.
  bool english = s_language == ShellLanguageEnglish;
  s_language_english = english;
  prv_pref_store(PREF_KEY_LANG_ENGLISH, &english, sizeof(english));
  language_pack_set_resource(shell_prefs_get_language_resource_id());
  system_resource_language_changed();
  return true;
}

// Normalize QuickLaunchPreference: enabled must be false if UUID is invalid
static void prv_normalize_quick_launch_pref(QuickLaunchPreference *pref) {
  if (uuid_is_invalid(&pref->uuid)) {
    pref->enabled = false;
  }
}

static bool prv_set_s_quick_launch_up(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_up = *pref;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_quick_launch_down(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_down = *pref;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_quick_launch_select(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_select = *pref;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_quick_launch_back(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_back = *pref;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_quick_launch_single_click_up(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_single_click_up = *pref;
  return true;
}

static bool prv_set_s_quick_launch_single_click_down(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_single_click_down = *pref;
  return true;
}

static bool prv_set_s_quick_launch_combo_back_up(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_combo_back_up = *pref;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_quick_launch_combo_up_down(QuickLaunchPreference *pref) {
  prv_normalize_quick_launch_pref(pref);
  s_quick_launch_combo_up_down = *pref;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_quick_launch_setup_opened(uint8_t *version) {
  s_quick_launch_setup_opened = *version;
  return true;
}

static bool prv_set_s_default_watchface(Uuid *uuid) {
  s_default_watchface = *uuid;
  return true;
}

static bool prv_set_s_welcome_version(uint8_t *version) {
  s_welcome_version = *version;
  return true;
}

static bool prv_set_s_activity_preferences(ActivitySettings *new_settings) {
  bool invalid_data = false;

  if (new_settings->height_mm <= 0) {
    new_settings->height_mm = ACTIVITY_DEFAULT_HEIGHT_MM;
    invalid_data = true;
  }

  if (new_settings->weight_dag <= 0) {
    new_settings->weight_dag = ACTIVITY_DEFAULT_WEIGHT_DAG;
    invalid_data = true;
  }

  if (!(new_settings->gender == ActivityGenderMale ||
        new_settings->gender == ActivityGenderFemale ||
        new_settings->gender == ActivityGenderOther)) {
    new_settings->gender = ACTIVITY_DEFAULT_GENDER;
    invalid_data = true;
  }

  if (new_settings->age_years <= 0) {
    new_settings->age_years = ACTIVITY_DEFAULT_AGE_YEARS;
    invalid_data = true;
  }

  // Ensure activity is enabled before trying to start tracking. This is necessary because
  // services_set_runlevel() may have already run before activity was initialized (e.g., when
  // time is not valid at boot), which means the enabled_run_level flag was never set.
  // Without this, activity_start_tracking() will fail to start tracking on first boot.
  if (activity_is_initialized()) {
    activity_set_enabled(true);
  }

  if (new_settings->tracking_enabled) {
    activity_start_tracking(false);
  } else {
    activity_stop_tracking();
  }

  s_activity_preferences = *new_settings;

  // If we received invalid data, we return false, so that prefs_private_handle_blob_db_event
  // will rewrite s_activity_preferences to the backing file
  return !invalid_data;
}

static bool prv_set_s_activity_activation_timestamp(uint32_t *timestamp) {
  s_activity_activation_timestamp = *timestamp;
  return true;
}

static bool prv_set_s_activity_activation_delay_insight(uint32_t *insight_bitmask) {
  s_activity_activation_delay_insight = *insight_bitmask;
  return true;
}

static bool prv_set_s_activity_prefs_health_app_opened(uint8_t *version) {
  s_activity_prefs_health_app_opened = *version;
  return true;
}

static bool prv_set_s_activity_prefs_workout_app_opened(uint8_t *version) {
  s_activity_prefs_workout_app_opened = *version;
  return true;
}

static bool prv_set_s_activity_sleep_algorithm(uint8_t *algorithm) {
  if (*algorithm >= ActivitySleepAlgorithmCount) {
    s_activity_sleep_algorithm = ActivitySleepAlgorithm_VanHees;
    return false;
  }
  s_activity_sleep_algorithm = *algorithm;
  return true;
}

// Unknown styles, e.g. synced from a newer phone app, are kept and read as the standard one
static bool prv_set_s_activity_insights_style(uint8_t *style) {
  s_activity_insights_style = *style;
  return true;
}

static bool prv_set_s_activity_summary_minute(uint16_t *minute) {
  const bool valid = *minute < PBL_MIN_PER_DAY;
  s_activity_summary_minute = valid ? *minute : ACTIVITY_DEFAULT_SUMMARY_MINUTE;
  return valid;
}

static bool prv_set_s_alarms_app_opened(uint8_t *version) {
  s_alarms_app_opened = *version;
  return true;
}

static bool prv_set_s_activity_hr_preferences(HeartRatePreferences *new_settings) {
  if (new_settings->resting_hr > new_settings->elevated_hr ||
      new_settings->elevated_hr > new_settings->max_hr ||
      new_settings->zone1_threshold > new_settings->zone2_threshold ||
      new_settings->zone2_threshold > new_settings->zone3_threshold) {
    s_activity_hr_preferences = (HeartRatePreferences)ACTIVITY_HEART_RATE_DEFAULT_PREFERENCES;
    return false;
  }

  s_activity_hr_preferences = *new_settings;
  return true;
}

static bool prv_set_s_activity_hrm_preferences(ActivityHRMSettings *new_settings) {
  // Set the preference before calling `hrm_manager_enable` because it actually queries
  // for the setting
  s_activity_hrm_preferences = *new_settings;

#ifdef CONFIG_SERVICE_HRM
  hrm_manager_handle_prefs_changed();
#endif // CONFIG_SERVICE_HRM
  return true;
}

static bool prv_set_s_activity_spo2_preferences(ActivitySpO2Settings *new_settings) {
  s_activity_spo2_preferences = *new_settings;

#ifdef CONFIG_SERVICE_HRM
  hrm_manager_handle_prefs_changed();
#endif // CONFIG_SERVICE_HRM
  return true;
}

static uint8_t prv_set_s_timeline_settings_opened(uint8_t *version) {
  s_timeline_settings_opened = *version;
  return true;
}

// Callback to run timeline_peek_set_enabled on Main task.
// This is needed because animation scheduling requires running on Main or App task,
// but settings sync runs from a different task context.
static void prv_timeline_peek_set_enabled_callback(void *data) {
  timeline_peek_set_enabled(s_timeline_peek_enabled);
}

static bool prv_set_s_timeline_peek_enabled(bool *enabled) {
  s_timeline_peek_enabled = *enabled;
  main_work_call(prv_timeline_peek_set_enabled_callback, nullptr);
  return true;
}

static bool prv_set_s_timeline_peek_before_time_m(uint16_t *before_time_m) {
  s_timeline_peek_before_time_m = *before_time_m;
  timeline_peek_set_show_before_time(*before_time_m * PBL_SEC_PER_MIN);
  return true;
}

#if TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED
static bool prv_set_s_timeline_peek_unsupported_face_mode(uint8_t *mode) {
  if (*mode >= TimelinePeekUnsupportedFaceModeCount) {
    s_timeline_peek_unsupported_face_mode = TimelinePeekUnsupportedFaceMode_None;
    return false;
  }
  s_timeline_peek_unsupported_face_mode = *mode;
  return true;
}
#endif

static bool prv_set_s_coredump_on_request_enabled(bool *enabled) {
  s_coredump_on_request_enabled = *enabled;
  return true;
}

static bool prv_set_s_accel_shake_log_info_enabled(bool *enabled) {
  s_accel_shake_log_info_enabled = *enabled;
  return true;
}

static bool prv_set_s_vibe_log_info_enabled(bool *enabled) {
  s_vibe_log_info_enabled = *enabled;
#ifdef CONFIG_SERVICE_ALERTS_LOG_LEVEL_RUNTIME
  PBL_LOG_MODULE_LEVEL_SET(service_alerts,
                           *enabled ? LOG_LEVEL_DEBUG : CONFIG_SERVICE_ALERTS_LOG_LEVEL);
#endif
#ifdef CONFIG_SERVICE_VIBES_LOG_LEVEL_RUNTIME
  PBL_LOG_MODULE_LEVEL_SET(service_vibes,
                           *enabled ? LOG_LEVEL_DEBUG : CONFIG_SERVICE_VIBES_LOG_LEVEL);
#endif
#ifdef CONFIG_SERVICE_VIBE_PATTERN_LOG_LEVEL_RUNTIME
  PBL_LOG_MODULE_LEVEL_SET(service_vibe_pattern,
                           *enabled ? LOG_LEVEL_DEBUG : CONFIG_SERVICE_VIBE_PATTERN_LOG_LEVEL);
#endif
  return true;
}

static bool prv_set_s_settings_dbs_compacted_v1(bool *done) {
  s_settings_dbs_compacted_v1 = *done;
  return true;
}

static bool prv_set_s_als_threshold_migrated_v1(bool *done) {
  s_als_threshold_migrated_v1 = *done;
  return true;
}

static bool prv_set_s_als_threshold_migrated_v2(bool *done) {
  s_als_threshold_migrated_v2 = *done;
  return true;
}

static bool prv_set_s_saver_intensity_migrated_v1(bool *done) {
  s_saver_intensity_migrated_v1 = *done;
  return true;
}

#ifdef CONFIG_APP_SCALING
static bool prv_set_s_legacy_app_render_mode(uint8_t *mode) {
  if (*mode >= LegacyAppRenderModeCount) {
    s_legacy_app_render_mode = LegacyAppRenderMode_ScalingNearest;
    return false;
  }
  s_legacy_app_render_mode = *mode;
  return true;
}
#endif

// Valid theme colors (unified scheme)
// Must match s_color_definitions in settings_themes.h
static bool prv_is_valid_theme_color(GColor color) {
  // GColorClear means "use default"
  if (color.argb == GColorClear.argb) {
    return true;
  }
  // Valid colors from settings_themes.h
  static const uint8_t valid_colors[] = {
    GColorSunsetOrangeARGB8,   // Red
    GColorChromeYellowARGB8,   // Orange
    GColorYellowARGB8,         // Yellow
    GColorGreenARGB8,          // Green
    GColorCyanARGB8,           // Cyan
    GColorVividCeruleanARGB8,  // Light Blue
    GColorBabyBlueEyesARGB8,   // Periwinkle
    GColorLavenderIndigoARGB8, // Purple
    GColorShockingPinkARGB8,   // Magenta
    GColorBrilliantRoseARGB8,  // Pink
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(valid_colors); i++) {
    if (color.argb == valid_colors[i]) {
      return true;
    }
  }
  return false;
}

static bool prv_set_s_theme_highlight_color(GColor *color) {
  if (!prv_is_valid_theme_color(*color)) {
    PBL_LOG_WRN("Invalid menu highlight color 0x%02x, using default", color->argb);
    s_theme_highlight_color = GColorVividCerulean;
    return false; // Reject invalid value
  }
  s_theme_highlight_color = *color;
  return true;
}

//! Only the durations the Settings UI offers. Anything holding Back for much
//! longer runs into the PMIC's ~8 s back-button reset.
static bool prv_button_lock_hold_ms_is_valid(uint32_t hold_ms) {
  switch (hold_ms) {
    case 1000:
    case 2000:
    case 3000:
    case 5000:
      return true;
    default:
      return false;
  }
}

static bool prv_set_s_button_lock_hold_ms(uint32_t *hold_ms) {
  if (!prv_button_lock_hold_ms_is_valid(*hold_ms)) {
    s_button_lock_hold_ms = BUTTON_LOCK_HOLD_MS_DEFAULT;
    return false;
  }
  s_button_lock_hold_ms = *hold_ms;
  return true;
}

static bool prv_set_s_button_lock_combo(ButtonLockCombo *combo) {
  const bool valid = (*combo < ButtonLockComboCount);
  s_button_lock_combo = valid ? *combo : ButtonLockComboOff;
  button_lock_handle_prefs_changed();
  return valid;
}

//! Only the durations the Settings UI offers.
static bool prv_button_lock_auto_ms_is_valid(uint32_t auto_ms) {
  switch (auto_ms) {
    case 0:
    case 10000:
    case 30000:
    case 60000:
    case 300000:
      return true;
    default:
      return false;
  }
}

static bool prv_set_s_button_lock_auto_ms(uint32_t *auto_ms) {
  const bool valid = prv_button_lock_auto_ms_is_valid(*auto_ms);
  // Off: an unknown duration must never lock the watch unexpectedly.
  s_button_lock_auto_ms = valid ? *auto_ms : 0;
  button_lock_handle_prefs_changed();
  return valid;
}

static bool prv_set_s_button_lock_auto_paused(bool *paused) {
  s_button_lock_auto_paused = *paused;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_button_lock_auto_scope(ButtonLockAutoScope *scope) {
  const bool valid = (*scope < ButtonLockAutoScopeCount);
  s_button_lock_auto_scope = valid ? *scope : ButtonLockAutoScopeBoth;
  button_lock_handle_prefs_changed();
  return valid;
}

static bool prv_set_s_button_lock_auto_not_charging(bool *enabled) {
  s_button_lock_auto_not_charging = *enabled;
  button_lock_handle_prefs_changed();
  return true;
}

static bool prv_set_s_menu_scroll_wrap_around(bool *enabled) {
  s_menu_scroll_wrap_around = *enabled;
  return true;
}

static bool prv_set_s_menu_scroll_vibe_behavior(MenuScrollVibeBehavior *new_behavior) {
  if (*new_behavior >= MenuScrollVibeBehaviorsCount) {
    s_menu_scroll_vibe_behavior = MenuScrollNoVibe;
    return false;
  }
  s_menu_scroll_vibe_behavior = *new_behavior;
  return true;
}

static bool prv_set_s_music_show_volume_controls(bool *enabled) {
  s_music_show_volume_controls = *enabled;
  return true;
}

static bool prv_set_s_music_show_progress_bar(bool *enabled) {
  s_music_show_progress_bar = *enabled;
  return true;
}

static bool prv_set_s_music_show_album_art(bool *enabled) {
  s_music_show_album_art = *enabled;
  return true;
}

static bool prv_set_s_dark_mode(uint8_t *mode) {
  if (*mode >= DarkModeCount) {
    s_dark_mode = DarkModeOff;
    dark_mode_updater_prefs_changed();
    return false;
  }
  s_dark_mode = *mode;
  dark_mode_updater_prefs_changed();
  return true;
}

static bool prv_set_s_dark_mode_schedule(DarkModeSchedule *schedule) {
  if (schedule->from_hour >= 24 || schedule->from_minute >= 60 || schedule->to_hour >= 24 ||
      schedule->to_minute >= 60) {
    s_dark_mode_schedule = (DarkModeSchedule)DEFAULT_DARK_MODE_SCHEDULE;
    dark_mode_updater_prefs_changed();
    return false;
  }
  s_dark_mode_schedule = *schedule;
  dark_mode_updater_prefs_changed();
  return true;
}

// ------------------------------------------------------------------------------------
// Table of all prefs
typedef bool (*PrefSetHandler)(const void *value, size_t val_len);
typedef struct {
  const char *key;
  void *value;
  uint16_t value_len;
  PrefSetHandler handler;
} PrefsTableEntry;

// The PREFS_DECLARE_HANDLER creates a springboard function with a generic signature
// (of type PrefSetHandler) which simply calls into the specialized function prv_set_<var_name>
// after dereferencing the void* argument using the right type for that pref
#define PREFS_MACRO(name, var)                                        \
  static bool prv_set_##var##_cb(const void *value, size_t val_len) { \
    return prv_set_##var((typeof(var) *)value);                       \
  }
#include "prefs_values.h.inc"
#undef PREFS_MACRO

// Create a time containing the key name and global variable name for each pref
#define PREFS_MACRO(key, var) {key, &var, sizeof(var), prv_set_##var##_cb},
static const PrefsTableEntry s_prefs_table[] = {
#include "prefs_values.h.inc"

};
#undef PREFS_MACRO

// ------------------------------------------------------------------------------------
static void prv_convert_deprecated_backlight_behaviour_key(struct pbl_settings_file *file) {
  // if present, convert deprecated BACKLIGHT_BEHAVIOUR key to the two new separate keys
  if (pbl_settings_exists(file, PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED,
                          sizeof(PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED))) {
    bool temp;
    BacklightBehaviour backlight_behaviour = BacklightBehaviour_Auto;
    pbl_settings_get(file, PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED,
                     sizeof(PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED), &backlight_behaviour,
                     sizeof(backlight_behaviour));
    temp = (backlight_behaviour != BacklightBehaviour_Off);
    pbl_settings_set(file, PREF_KEY_BACKLIGHT_ENABLED, sizeof(PREF_KEY_BACKLIGHT_ENABLED), &temp,
                     sizeof(temp));
    temp = (backlight_behaviour != BacklightBehaviour_On);
    pbl_settings_set(file, PREF_KEY_BACKLIGHT_AMBIENT_SENSOR_ENABLED,
                     sizeof(PREF_KEY_BACKLIGHT_AMBIENT_SENSOR_ENABLED), &temp, sizeof(temp));
    pbl_settings_delete(file, PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED,
                        sizeof(PREF_KEY_BACKLIGHT_BEHAVIOUR_DEPRECATED));
  }
}

#ifdef CONFIG_DYNAMIC_BACKLIGHT
static void prv_convert_deprecated_dynamic_intensity_key(struct pbl_settings_file *file) {
  // If present, convert the deprecated dynamic-intensity bool to the mode enum:
  // enabled -> Standard, disabled -> Off.
  if (pbl_settings_exists(file, PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED,
                          sizeof(PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED))) {
    bool enabled = true;
    pbl_settings_get(file, PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED,
                     sizeof(PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED), &enabled,
                     sizeof(enabled));
    const uint8_t mode = enabled ? BacklightDynamicMode_Standard : BacklightDynamicMode_Off;
    pbl_settings_set(file, PREF_KEY_BACKLIGHT_DYNAMIC_MODE, sizeof(PREF_KEY_BACKLIGHT_DYNAMIC_MODE),
                     &mode, sizeof(mode));
    pbl_settings_delete(file, PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED,
                        sizeof(PREF_KEY_BACKLIGHT_DYNAMIC_INTENSITY_DEPRECATED));
  }
}
#endif

// hrmPreferences gained fields twice without a version tag, and the loader below only
// accepts an exact size match. A short record would otherwise be skipped on every boot,
// silently replacing the user's settings with the defaults (HR on, 10 minute interval).
// Fields have only ever been appended, so a short record is a valid prefix of the
// current struct and the trailing fields keep their defaults.
static void prv_migrate_activity_hrm_prefs(struct pbl_settings_file *file) {
  const size_t key_len = sizeof(PREF_KEY_ACTIVITY_HRM_PREFERENCES);
  const int stored_len = pbl_settings_get_len(file, PREF_KEY_ACTIVITY_HRM_PREFERENCES, key_len);
  if (stored_len <= 0 || stored_len >= (int)sizeof(ActivityHRMSettings)) {
    return;
  }

  ActivityHRMSettings settings = ACTIVITY_HRM_DEFAULT_PREFERENCES;
  if (pbl_settings_get(file, PREF_KEY_ACTIVITY_HRM_PREFERENCES, key_len, &settings, stored_len) !=
      0) {
    return;
  }

  PBL_LOG_INFO("Widening %d byte hrmPreferences record", stored_len);
  pbl_settings_set(file, PREF_KEY_ACTIVITY_HRM_PREFERENCES, key_len, &settings, sizeof(settings));
}

// Locally written keys include the null terminator, phone-originated BlobDB writes may not.
static bool prv_take_legacy_bool(struct pbl_settings_file *file, const char *key, bool *value) {
  bool found = false;
  for (size_t key_len = strlen(key); key_len <= strlen(key) + 1; key_len++) {
    if (pbl_settings_get_len(file, key, key_len) != sizeof(*value)) {
      continue;
    }
    if (pbl_settings_get(file, key, key_len, value, sizeof(*value)) == 0) {
      found = true;
    }
    pbl_settings_delete(file, key, key_len);
  }
  return found;
}

// spo2Preferences started as a 1 byte interval-only record, with the on/off and
// during-activities toggles stored under keys of their own.
static void prv_migrate_activity_spo2_prefs(struct pbl_settings_file *file) {
  const size_t key_len = sizeof(PREF_KEY_ACTIVITY_SPO2_PREFERENCES);
  const int stored_len = pbl_settings_get_len(file, PREF_KEY_ACTIVITY_SPO2_PREFERENCES, key_len);
  if (stored_len >= (int)sizeof(ActivitySpO2Settings)) {
    return;
  }

  ActivitySpO2Settings settings = ACTIVITY_SPO2_DEFAULT_PREFERENCES;
  bool migrate = false;
  if (stored_len == (int)sizeof(settings.measurement_interval)) {
    migrate = pbl_settings_get(file, PREF_KEY_ACTIVITY_SPO2_PREFERENCES, key_len,
                               &settings.measurement_interval,
                               sizeof(settings.measurement_interval)) == 0;
  }
  migrate |= prv_take_legacy_bool(file, "bloodOxygenPreferences", &settings.enabled);
  migrate |= prv_take_legacy_bool(file, "bloodOxygenActivityPreferences",
                                  &settings.activity_tracking_enabled);
  if (!migrate) {
    return;
  }

  PBL_LOG_INFO("Migrating %d byte spo2Preferences record", stored_len);
  pbl_settings_set(file, PREF_KEY_ACTIVITY_SPO2_PREFERENCES, key_len, &settings, sizeof(settings));
}

// ------------------------------------------------------------------------------------
static void prv_pref_set(const char *key, const void *value, size_t val_len);

void shell_prefs_init(void) {
  // Loaded from /shellpref below; reset so a re-init reflects flash, not RAM.
  s_saver_intensity_migrated_v1 = false;
#ifdef CONFIG_SOC_QEMU_PEBBLE
  s_backlight_intensity = BACKLIGHT_INTENSITY_MAX; // Blinding
#else
  // Match the Standard preset so fresh devices report Mode: Standard.
  s_backlight_intensity = s_backlight_preset_settings[BacklightPreset_Standard].intensity;
#endif

  struct pbl_settings_file file = {};
  if (pbl_settings_open(&file, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN) != 0) {
    return;
  }

  prv_convert_deprecated_backlight_behaviour_key(&file);
#ifdef CONFIG_DYNAMIC_BACKLIGHT
  prv_convert_deprecated_dynamic_intensity_key(&file);
#endif
  prv_migrate_activity_hrm_prefs(&file);
  prv_migrate_activity_spo2_prefs(&file);

#if !TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED
  {
    // Discard any watchface-fit pref synced from a watch model that supports it.
    // Check both key forms: locally-written keys include the null terminator,
    // phone-originated BlobDB writes may not.
    static const char *const fit_key = "timelineQuickViewWatchfaceFit";
    for (size_t key_len = strlen(fit_key); key_len <= strlen(fit_key) + 1; key_len++) {
      if (pbl_settings_get_len(&file, fit_key, key_len) > 0) {
        PBL_LOG_INFO("Discarding unsupported pref: %s", fit_key);
        pbl_settings_delete(&file, fit_key, key_len);
      }
    }
  }
#endif

  // Init state for each pref from our backing store
  uint32_t num_entries = PBL_ARRAY_SIZE(s_prefs_table);
  const PrefsTableEntry *entry = s_prefs_table;
  for (uint32_t i = 0; i < num_entries; i++, entry++) {
    // Keys in the backing store include the null terminator, so we add 1 to key_len
    size_t key_len = strlen(entry->key) + 1;
    if (pbl_settings_get_len(&file, entry->key, key_len) == entry->value_len) {
      pbl_settings_get(&file, entry->key, key_len, entry->value, entry->value_len);
    }
  }

  pbl_settings_close(&file);

  // Loading preferences bypasses their setters.
  prv_set_s_vibe_log_info_enabled(&s_vibe_log_info_enabled);

  if (!prv_backlight_intensity_is_valid(s_backlight_intensity)) {
    s_backlight_intensity = BACKLIGHT_INTENSITY_DEFAULT;
  }

  // The boot load above bypasses the validating setters, so clamp here.
  if (s_backlight_preset >= BacklightPresetCount) {
    s_backlight_preset = BacklightPreset_Advanced;
  }

#if CONFIG_BACKLIGHT_BATTERY_SAVER_INTENSITY != BACKLIGHT_INTENSITY_MEDIUM
  // One-time: Battery Saver used to store BACKLIGHT_INTENSITY_MEDIUM on every
  // board. Move watches still exactly on the old Saver settings to the board's
  // Saver cap, so they keep reporting Battery Saver instead of Advanced.
  if (!s_saver_intensity_migrated_v1) {
    if (s_backlight_preset == BacklightPreset_BatterySaver &&
        s_backlight_intensity == BACKLIGHT_INTENSITY_MEDIUM) {
      s_backlight_intensity = CONFIG_BACKLIGHT_BATTERY_SAVER_INTENSITY;
      if (backlight_get_preset() == BacklightPreset_BatterySaver) {
        prv_pref_store(PREF_KEY_BACKLIGHT_INTENSITY, &s_backlight_intensity,
                       sizeof(s_backlight_intensity));
      } else {
        s_backlight_intensity = BACKLIGHT_INTENSITY_MEDIUM;
      }
    }
    const bool migrated = true;
    prv_pref_set(PREF_KEY_SAVER_INTENSITY_MIGRATED_V1, &migrated, sizeof(migrated));
  }
#endif

#if defined(CONFIG_ALS_W1160)
  // One-time: the W1160 scale rework left old-scale ambient thresholds far below
  // current readings (backlight stuck off). Drop any stored override so the
  // device follows the new board default.
  if (!s_als_threshold_migrated_v1) {
    s_backlight_ambient_threshold = CONFIG_SERVICE_LIGHT_DARK_THRESHOLD;
    struct pbl_settings_file mfile = {};
    if (pbl_settings_open(&mfile, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN) == 0) {
      pbl_settings_delete(&mfile, PREF_KEY_BACKLIGHT_AMBIENT_THRESHOLD,
                          sizeof(PREF_KEY_BACKLIGHT_AMBIENT_THRESHOLD));
      pbl_settings_close(&mfile);
    }
    const bool migrated = true;
    prv_pref_set(PREF_KEY_ALS_THRESHOLD_MIGRATED_V1, &migrated, sizeof(migrated));
  }

  // One-time: the ALS pipeline switched from raw counts to lux, so stored
  // threshold overrides are in the wrong unit (~5x too high). Drop them so
  // the device follows the new lux board defaults.
  if (!s_als_threshold_migrated_v2) {
    s_backlight_ambient_threshold = CONFIG_SERVICE_LIGHT_DARK_THRESHOLD;
    struct pbl_settings_file v2file = {};
    if (pbl_settings_open(&v2file, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN) == 0) {
      pbl_settings_delete(&v2file, PREF_KEY_BACKLIGHT_AMBIENT_THRESHOLD,
                          sizeof(PREF_KEY_BACKLIGHT_AMBIENT_THRESHOLD));
#ifdef CONFIG_DYNAMIC_BACKLIGHT
      // Scrub the removed dyn-backlight-min-threshold pref while we're here.
      pbl_settings_delete(&v2file, PREF_KEY_DYNAMIC_BACKLIGHT_MIN_THRESHOLD,
                          sizeof(PREF_KEY_DYNAMIC_BACKLIGHT_MIN_THRESHOLD));
#endif
      pbl_settings_close(&v2file);
    }
    const bool migrated_v2 = true;
    prv_pref_set(PREF_KEY_ALS_THRESHOLD_MIGRATED_V2, &migrated_v2, sizeof(migrated_v2));
  }
#endif

  light_set_dark_threshold(s_backlight_ambient_threshold);

  // Initialize prefs sync (must be after prefs are loaded)
  prefs_sync_init();

  // Update accelerometer sensitivity with the loaded value
#ifdef CONFIG_ACCEL_SENSITIVITY
  accel_manager_update_sensitivity(s_motion_sensitivity);
#endif

  // Subscribe to shake events for motion backlight only if the setting is enabled
  accel_manager_set_motion_backlight_enabled(s_backlight_motion_enabled);

  // Enable touch sensor for touch backlight only if the setting is not Off
#ifdef CONFIG_TOUCH
  touch_set_backlight_enabled(s_backlight_touch_wake != BacklightTouchWake_Off);
  touch_service_set_globally_enabled(s_touch_enabled);
  touch_nav_set_enabled(prv_touch_navigation_effective());
#endif

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  light_handle_color_prefs_changed();
#endif
}

// ------------------------------------------------------------------------------------
// Find the PrefsTableEntry for the given key
static const PrefsTableEntry *prv_prefs_entry(const uint8_t *key, size_t key_len) {
  uint32_t num_entries = PBL_ARRAY_SIZE(s_prefs_table);
  const PrefsTableEntry *entry = s_prefs_table;
  for (uint32_t i = 0; i < num_entries; i++, entry++) {
    if (!strncmp((const char *)key, entry->key, key_len)) {
      return entry;
    }
  }
  PBL_LOG_WRN("Unrecognized key: %s", (const char *)key);
  return nullptr;
}

// ------------------------------------------------------------------------------------
// Set the backing store for a pref
static bool prv_set_pref_backing(const PrefsTableEntry *entry, const void *value, int value_len) {
  if (value_len != entry->value_len) {
    PBL_LOG_WRN("Attempt to set %s using invalid value_len of %" PRIu32 "", entry->key,
                (uint32_t)value_len);
    return false;
  }

  int rv = -EIO;
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  {
    struct pbl_settings_file file = {};
    if (pbl_settings_open(&file, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN) == 0) {
      // Keys in the backing store include the null terminator, so we add 1 to key_len
      rv = pbl_settings_set(&file, entry->key, strlen(entry->key) + 1, value, value_len);
      if (rv < 0) {
        PBL_LOG_WRN("Failed to set pref '%s' (%d)", entry->key, rv);
      }
      pbl_settings_close(&file);
    }
  }
  pbl_mutex_unlock(&s_mutex);
  return (rv == 0);
}

// ------------------------------------------------------------------------------------
// Convenience function used to update the state AND set the backing for a pref. This is
// used by the functions below that are called by the firmware to change prefs (i.e.
// shell_prefs_set.*, backlight_set.*, etc.).
static void prv_pref_set(const char *key, const void *value, size_t val_len) {
  // Find the entry for this key
  const PrefsTableEntry *entry = prv_prefs_entry((const uint8_t *)key, strlen(key));

  // validate the key and value length
  PBL_ASSERT(entry != nullptr, "Key %s not found", key);
  PBL_ASSERT(val_len == entry->value_len,
             "Attempt to set %s using invalid value_len of %" PRIu32 "", entry->key,
             (uint32_t)val_len);

  // Call the update handler
  if (!entry->handler(value, val_len)) {
    // Store the value the handler left instead
    PBL_LOG_WRN("Invalid value for pref %s", key);
    prv_set_pref_backing(entry, entry->value, entry->value_len);
    return;
  }

  // Update the backing store
  prv_set_pref_backing(entry, value, val_len);
}

// Updates only the backing store of a pref whose state the caller already set
static void prv_pref_store(const char *key, const void *value, size_t val_len) {
  const PrefsTableEntry *entry = prv_prefs_entry((const uint8_t *)key, strlen(key));
  PBL_ASSERT(entry != nullptr, "Key %s not found", key);
  prv_set_pref_backing(entry, value, val_len);
}

// ------------------------------------------------------------------------------------
// Exported function used by blob_db API to set the backing store for a specific key
bool prefs_private_write_backing(const uint8_t *key, size_t key_len, const void *value,
                                 int value_len) {
  const PrefsTableEntry *entry = prv_prefs_entry(key, key_len);
  if (!entry) {
    return false;
  }

  return prv_set_pref_backing(entry, value, value_len);
}

// ------------------------------------------------------------------------------------
// Exported function used by blob_db API to get the length of a value in our backing store
int prefs_private_get_backing_len(const uint8_t *key, size_t key_len) {
  const PrefsTableEntry *entry = prv_prefs_entry(key, key_len);
  if (!entry) {
    return 0;
  }
  return entry->value_len;
}

// ------------------------------------------------------------------------------------
// Exported function used by blob_db API to read our backing store
bool prefs_private_read_backing(const uint8_t *key, size_t key_len, void *value, int value_len) {
  const PrefsTableEntry *entry = prv_prefs_entry(key, key_len);
  if (!entry) {
    return false;
  }

  if (value_len != entry->value_len) {
    PBL_LOG_WRN("Attempt to read %s using invalid value_len of %" PRIu32 "", entry->key,
                (uint32_t)value_len);
    return false;
  }

  bool success = false;
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  {
    struct pbl_settings_file file = {};
    if (pbl_settings_open(&file, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN) == 0) {
      // Keys in the backing store include the null terminator
      // Use strlen(entry->key) + 1 to match how it was written, since key_len from
      // BlobDB may or may not include the null terminator
      success =
          (pbl_settings_get(&file, entry->key, strlen(entry->key) + 1, value, value_len) == 0);
      pbl_settings_close(&file);
    }
  }
  pbl_mutex_unlock(&s_mutex);
  return success;
}

void prefs_private_lock(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
}

void prefs_private_unlock(void) {
  pbl_mutex_unlock(&s_mutex);
}

// A preset synced from the phone only stores the preset key; apply its settings
// like the watch UI does. Deferred so the applied values sync back to the phone.
static void prv_apply_synced_backlight_preset(void *unused) {
  const BacklightPreset preset = (BacklightPreset)s_backlight_preset;
  if (preset < BacklightPreset_Advanced && backlight_get_preset() != preset) {
    backlight_set_preset(preset);
  }
}

// ------------------------------------------------------------------------------------
// Called from Main when we get a blob DB event. We take this opportunity to update the state
// of the given pref
static void prv_pref_updated(const PrefsTableEntry *entry, const uint8_t *key, size_t key_len) {
  // Call the state update handler in case this pref needs to take other action besides
  // just updating the global
  if (!entry->handler(entry->value, entry->value_len)) {
    // If the handler returns false, that means it reset the global back to the default,
    // so we should write the new value to the backing
    prefs_private_write_backing(key, key_len, entry->value, entry->value_len);
  }

  if (entry->value == &s_backlight_preset) {
    pbl_sys_work_call(prv_apply_synced_backlight_preset, nullptr);
  }

  // Notify UI that a preference changed so it can refresh
  pbl_wire_publish(&prefs_chan, (void *)entry->key);
}

void prefs_private_handle_blob_db_event(PebbleBlobDBEvent *event) {
  if (event->type != BlobDBEventTypeInsert) {
    return;
  }

  const PrefsTableEntry *entry = prv_prefs_entry(event->key, event->key_len);
  if (!entry) {
    return;
  }

  // Read in the updated value from the backing store
  bool success =
      prefs_private_read_backing(event->key, event->key_len, entry->value, entry->value_len);
  if (success) {
    prv_pref_updated(entry, event->key, event->key_len);
  }
}

void prefs_private_handle_blob_db_lost(void) {
  const PrefsTableEntry *entry = s_prefs_table;
  for (uint32_t i = 0; i < PBL_ARRAY_SIZE(s_prefs_table); i++, entry++) {
    // With its terminator, so that the key is not taken for the prefix of another one
    const uint8_t *key = (const uint8_t *)entry->key;
    const size_t key_len = strlen(entry->key) + 1;
    void *value = pbl_malloc_check(entry->value_len);
    // Only the prefs that changed, not to notify all of them
    if (prefs_private_read_backing(key, key_len, value, entry->value_len) &&
        (memcmp(value, entry->value, entry->value_len) != 0)) {
      memcpy(entry->value, value, entry->value_len);
      prv_pref_updated(entry, key, key_len);
    }
    pbl_free(value);
  }
}

// ========================================================================================
// Exported functions used by the firmware to read/change a preference.
// IMPORTANT: When implementing the *set* call, be sure to call prv_pref_set(). This does
// two things:
//   1.) It validates that the stored global matches the type of the passed in argument
//   2.) It insures that the flow will also work correctly for setting a pref from the
//        mobile side using a blob_db insert operation.
bool shell_prefs_get_clock_24h_style(void) {
  return s_clock_24h;
}

UnitsDistance shell_prefs_get_units_distance(void) {
  return s_units_distance;
}

void shell_prefs_set_units_distance(UnitsDistance new_unit) {
  uint8_t uint_new_unit = new_unit;
  prv_pref_set(PREF_KEY_UNITS_DISTANCE, &uint_new_unit, sizeof(uint_new_unit));
}

UnitsWind shell_prefs_get_units_wind(void) {
  if (s_units_wind == UnitsWind_FromDistance) {
    return (shell_prefs_get_units_distance() == UnitsDistance_Miles) ? UnitsWind_Mph
                                                                     : UnitsWind_KmH;
  }
  return s_units_wind;
}

UnitsTemperature shell_prefs_get_units_temperature(void) {
  if (s_units_temperature == UnitsTemperature_FromDistance) {
    return (shell_prefs_get_units_distance() == UnitsDistance_Miles) ? UnitsTemperature_Fahrenheit
                                                                     : UnitsTemperature_Celsius;
  }
  return s_units_temperature;
}

void shell_prefs_set_clock_24h_style(bool is24h) {
  prv_pref_set(PREF_KEY_CLOCK_24H, &is24h, sizeof(is24h));
}

bool shell_prefs_is_timezone_source_manual(void) {
  return s_clock_timezone_source_is_manual;
}

void shell_prefs_set_timezone_source_manual(bool manual) {
  prv_pref_set(PREF_KEY_CLOCK_TIMEZONE_SOURCE_IS_MANUAL, &manual, sizeof(manual));
}

bool shell_prefs_is_time_source_manual(void) {
  return s_clock_time_source_is_manual;
}

void shell_prefs_set_time_source_manual(bool manual) {
  prv_pref_set(PREF_KEY_CLOCK_TIME_SOURCE_IS_MANUAL, &manual, sizeof(manual));
}

void shell_prefs_set_automatic_timezone_id(int16_t timezone_id) {
  prv_pref_set(PREF_KEY_CLOCK_PHONE_TIMEZONE_ID, &timezone_id, sizeof(timezone_id));
}

int16_t shell_prefs_get_automatic_timezone_id(void) {
  return s_clock_phone_timezone_id;
}

// Emulate the old BacklightBehaviour type for analytics.
// This is a deprecated method and should not be called by new code.
BacklightBehaviour backlight_get_behaviour(void) {
  if (s_backlight_enabled) {
    if (s_backlight_ambient_sensor_enabled) {
      return BacklightBehaviour_Auto;
    } else {
      return BacklightBehaviour_On;
    }
  } else {
    return BacklightBehaviour_Off;
  }
}

bool backlight_is_enabled(void) {
  return s_backlight_enabled;
}

void backlight_set_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_BACKLIGHT_ENABLED, &enabled, sizeof(enabled));
}

bool backlight_is_ambient_sensor_enabled(void) {
  return s_backlight_ambient_sensor_enabled;
}

void backlight_set_ambient_sensor_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_BACKLIGHT_AMBIENT_SENSOR_ENABLED, &enabled, sizeof(enabled));
}

uint32_t backlight_get_timeout_ms(void) {
  return s_backlight_timeout_ms;
}

void backlight_set_timeout_ms(uint32_t timeout_ms) {
  prv_pref_set(PREF_KEY_BACKLIGHT_TIMEOUT_MS, &timeout_ms, sizeof(timeout_ms));
}

uint8_t backlight_get_intensity(void) {
  return s_backlight_intensity;
}

void backlight_set_intensity(uint8_t percent_intensity) {
  PBL_ASSERTN(percent_intensity > 0 && percent_intensity <= 100);
  prv_pref_set(PREF_KEY_BACKLIGHT_INTENSITY, &percent_intensity, sizeof(percent_intensity));
}

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
uint32_t backlight_get_default_color(void) {
  return s_backlight_color;
}

void backlight_set_default_color(uint32_t rgb_color) {
  // Clamp to 24-bit packed RGB; upper byte is unused.
  rgb_color &= 0x00FFFFFFU;
  prv_pref_set(PREF_KEY_BACKLIGHT_COLOR, &rgb_color, sizeof(rgb_color));
}

bool backlight_day_night_color_is_enabled(void) {
  return s_backlight_color_day_night_enabled;
}

void backlight_day_night_color_set_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_BACKLIGHT_COLOR_DAY_NIGHT_ENABLED, &enabled, sizeof(enabled));
}

uint32_t backlight_get_night_color(void) {
  return s_backlight_color_night;
}

void backlight_set_night_color(uint32_t rgb_color) {
  rgb_color &= 0x00FFFFFFU;
  prv_pref_set(PREF_KEY_BACKLIGHT_COLOR_NIGHT, &rgb_color, sizeof(rgb_color));
}

uint16_t backlight_get_sunrise_minute(void) {
  return s_backlight_color_sunrise_minute;
}

void backlight_set_sunrise_minute(uint16_t minute) {
  prv_pref_set(PREF_KEY_BACKLIGHT_COLOR_SUNRISE_MINUTE, &minute, sizeof(minute));
}

uint16_t backlight_get_sunset_minute(void) {
  return s_backlight_color_sunset_minute;
}

void backlight_set_sunset_minute(uint16_t minute) {
  prv_pref_set(PREF_KEY_BACKLIGHT_COLOR_SUNSET_MINUTE, &minute, sizeof(minute));
}
#endif

bool backlight_is_motion_enabled(void) {
  return s_backlight_motion_enabled;
}

void backlight_set_motion_enabled(bool enable) {
  prv_pref_set(PREF_KEY_BACKLIGHT_MOTION, &enable, sizeof(enable));
}

BacklightTouchWake backlight_get_touch_wake(void) {
  return (BacklightTouchWake)s_backlight_touch_wake;
}

void backlight_set_touch_wake(BacklightTouchWake wake) {
  uint8_t value = (uint8_t)wake;
  prv_pref_set(PREF_KEY_BACKLIGHT_TOUCH, &value, sizeof(value));
}

bool touch_is_globally_enabled(void) {
  return s_touch_enabled;
}

void touch_set_globally_enabled(bool enable) {
  prv_pref_set(PREF_KEY_TOUCH_ENABLED, &enable, sizeof(enable));
}

bool touch_navigation_menu_is_enabled(void) {
  return s_touch_navigation_menu_enabled;
}

void touch_set_navigation_menu_enabled(bool enable) {
  prv_pref_set(PREF_KEY_TOUCH_NAVIGATION_MENU, &enable, sizeof(enable));
}

bool touch_navigation_notifications_is_enabled(void) {
  return s_touch_navigation_notifications_enabled;
}

void touch_set_navigation_notifications_enabled(bool enable) {
  prv_pref_set(PREF_KEY_TOUCH_NAVIGATION_NOTIFICATIONS, &enable, sizeof(enable));
}

bool touch_haptics_is_enabled(void) {
  return s_touch_haptics_enabled;
}

void touch_set_haptics_enabled(bool enable) {
  prv_pref_set(PREF_KEY_TOUCH_HAPTICS, &enable, sizeof(enable));
}

#ifdef CONFIG_DYNAMIC_BACKLIGHT
BacklightDynamicMode backlight_get_dynamic_mode(void) {
  return (BacklightDynamicMode)s_backlight_dynamic_mode;
}

void backlight_set_dynamic_mode(BacklightDynamicMode mode) {
  if (mode >= BacklightDynamicModeCount) {
    mode = BacklightDynamicMode_Standard;
  }
  const uint8_t value = (uint8_t)mode;
  prv_pref_set(PREF_KEY_BACKLIGHT_DYNAMIC_MODE, &value, sizeof(value));
}

bool backlight_is_dynamic_intensity_enabled(void) {
  return s_backlight_dynamic_mode != BacklightDynamicMode_Off;
}
#endif

BacklightPreset backlight_get_preset(void) {
  const uint8_t preset = s_backlight_preset;
  if (preset >= BacklightPreset_Advanced) {
    return BacklightPreset_Advanced;
  }
  // A preset is only reported while the underlying settings still match it;
  // they can drift independently (e.g. via phone sync). Every concrete preset
  // implies the backlight is on, so a disabled backlight also means Advanced.
  const BacklightPresetSettings *settings = &s_backlight_preset_settings[preset];
  if (!s_backlight_enabled ||
      (s_backlight_ambient_sensor_enabled != settings->ambient_sensor_enabled) ||
#ifdef CONFIG_DYNAMIC_BACKLIGHT
      (s_backlight_dynamic_mode != settings->dynamic_mode) ||
#endif
      (s_backlight_intensity != settings->intensity) ||
      (s_backlight_timeout_ms != settings->timeout_ms) ||
      (s_backlight_motion_enabled != settings->motion_enabled) ||
      (s_backlight_touch_wake != settings->touch_wake)) {
    return BacklightPreset_Advanced;
  }
  return (BacklightPreset)preset;
}

void backlight_set_preset(BacklightPreset preset) {
  if (preset >= BacklightPresetCount) {
    return;
  }
  const uint8_t value = (uint8_t)preset;
  prv_pref_set(PREF_KEY_BACKLIGHT_PRESET, &value, sizeof(value));
  if (preset == BacklightPreset_Advanced) {
    return;
  }
  // A concrete preset must re-enable the backlight: the only off toggle lives
  // in the Advanced-only submenu, which these presets hide.
  if (!backlight_is_enabled()) {
    backlight_set_enabled(true);
  }
  const BacklightPresetSettings *settings = &s_backlight_preset_settings[preset];
  backlight_set_ambient_sensor_enabled(settings->ambient_sensor_enabled);
#ifdef CONFIG_DYNAMIC_BACKLIGHT
  backlight_set_dynamic_mode(settings->dynamic_mode);
#endif
  backlight_set_intensity(settings->intensity);
  backlight_set_timeout_ms(settings->timeout_ms);
  backlight_set_motion_enabled(settings->motion_enabled);
  backlight_set_touch_wake(settings->touch_wake);
}

uint8_t shell_prefs_get_motion_sensitivity(void) {
  return s_motion_sensitivity;
}

void shell_prefs_set_motion_sensitivity(uint8_t sensitivity) {
  // Clamp to valid range
  if (sensitivity > 100) {
    sensitivity = 50;
  }
  prv_pref_set(PREF_KEY_MOTION_SENSITIVITY, &sensitivity, sizeof(sensitivity));
}

uint32_t backlight_get_ambient_threshold(void) {
  return s_backlight_ambient_threshold;
}

void backlight_set_ambient_threshold(uint32_t threshold) {
  // Validate threshold is within acceptable range
  if (threshold > PBL_ALS_LEVEL_MAX) {
    threshold = PBL_ALS_LEVEL_MAX;
  }
  if (threshold < 1) {
    threshold = 1;
  }
  prv_pref_set(PREF_KEY_BACKLIGHT_AMBIENT_THRESHOLD, &threshold, sizeof(threshold));
  light_set_dark_threshold(threshold);
}

#ifdef CONFIG_ORIENTATION_MANAGER
bool display_orientation_is_left(void) {
  return s_display_orientation_left;
}

void display_orientation_set_left(bool left) {
  prv_pref_set(PREF_KEY_DISPLAY_ORIENTATION_LEFT_HANDED, &left, sizeof(left));
}
#endif

bool shell_prefs_get_stationary_enabled(void) {
  return s_stationary_mode_enabled;
}

void shell_prefs_set_stationary_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_STATIONARY, &enabled, sizeof(enabled));
}

AppInstallId worker_preferences_get_default_worker(void) {
  return app_install_get_id_for_uuid(&s_default_worker);
}

void worker_preferences_set_default_worker(AppInstallId app_id) {
  Uuid uuid;
  app_install_get_uuid_for_install_id(app_id, &uuid);
  prv_pref_set(PREF_KEY_DEFAULT_WORKER, &uuid, sizeof(uuid));
}

bool quick_launch_is_enabled(ButtonId button) {
  switch (button) {
    case BUTTON_ID_UP:
      return s_quick_launch_up.enabled;
    case BUTTON_ID_DOWN:
      return s_quick_launch_down.enabled;
    case BUTTON_ID_SELECT:
      return s_quick_launch_select.enabled;
    case BUTTON_ID_BACK:
      return s_quick_launch_back.enabled;
    case NUM_BUTTONS:
      break;
  }
  return false;
}

AppInstallId quick_launch_get_app(ButtonId button) {
  Uuid *uuid = nullptr;
  switch (button) {
    case BUTTON_ID_UP:
      uuid = &s_quick_launch_up.uuid;
      break;
    case BUTTON_ID_DOWN:
      uuid = &s_quick_launch_down.uuid;
      break;
    case BUTTON_ID_SELECT:
      uuid = &s_quick_launch_select.uuid;
      break;
    case BUTTON_ID_BACK:
      uuid = &s_quick_launch_back.uuid;
      break;
    case NUM_BUTTONS:
      break;
  }
  PBL_ASSERTN(uuid);
  return app_install_get_id_for_uuid(uuid);
}

void quick_launch_set_app(ButtonId button, AppInstallId app_id) {
  QuickLaunchPreference pref = (QuickLaunchPreference){
    .enabled = true,
  };
  app_install_get_uuid_for_install_id(app_id, &pref.uuid);

  const char *key = nullptr;
  switch (button) {
    case BUTTON_ID_UP:
      key = PREF_KEY_QUICK_LAUNCH_UP;
      break;
    case BUTTON_ID_DOWN:
      key = PREF_KEY_QUICK_LAUNCH_DOWN;
      break;
    case BUTTON_ID_SELECT:
      key = PREF_KEY_QUICK_LAUNCH_SELECT;
      break;
    case BUTTON_ID_BACK:
      key = PREF_KEY_QUICK_LAUNCH_BACK;
      break;
    case NUM_BUTTONS:
      break;
  }
  PBL_ASSERTN(key);
  prv_pref_set(key, &pref, sizeof(pref));
}

void quick_launch_set_enabled(ButtonId button, bool enabled) {
  QuickLaunchPreference pref;

  const char *key = nullptr;
  switch (button) {
    case BUTTON_ID_UP:
      pref = s_quick_launch_up;
      key = PREF_KEY_QUICK_LAUNCH_UP;
      break;
    case BUTTON_ID_DOWN:
      pref = s_quick_launch_down;
      key = PREF_KEY_QUICK_LAUNCH_DOWN;
      break;
    case BUTTON_ID_SELECT:
      pref = s_quick_launch_select;
      key = PREF_KEY_QUICK_LAUNCH_SELECT;
      break;
    case BUTTON_ID_BACK:
      pref = s_quick_launch_back;
      key = PREF_KEY_QUICK_LAUNCH_BACK;
      break;
    case NUM_BUTTONS:
      break;
  }
  PBL_ASSERTN(key);
  pref.enabled = enabled;
  prv_pref_set(key, &pref, sizeof(pref));
}

void quick_launch_set_quick_launch_setup_opened(uint8_t version) {
  if (s_quick_launch_setup_opened != version) {
    s_quick_launch_setup_opened = version;
    prv_pref_set(PREF_KEY_QUICK_LAUNCH_SETUP_OPENED, &s_quick_launch_setup_opened,
                 sizeof(s_quick_launch_setup_opened));
  }
}

uint8_t quick_launch_get_quick_launch_setup_opened(void) {
  return s_quick_launch_setup_opened;
}

bool quick_launch_single_click_is_enabled(ButtonId button) {
  switch (button) {
    case BUTTON_ID_UP:
      return s_quick_launch_single_click_up.enabled;
    case BUTTON_ID_DOWN:
      return s_quick_launch_single_click_down.enabled;
    case BUTTON_ID_SELECT:
    case BUTTON_ID_BACK:
    case NUM_BUTTONS:
      break;
  }
  return false;
}

AppInstallId quick_launch_single_click_get_app(ButtonId button) {
  Uuid *uuid = nullptr;
  switch (button) {
    case BUTTON_ID_UP:
      uuid = &s_quick_launch_single_click_up.uuid;
      break;
    case BUTTON_ID_DOWN:
      uuid = &s_quick_launch_single_click_down.uuid;
      break;
    default:
      PBL_ASSERTN(0); // Should not reach here: invalid button id
      break;
  }
  return app_install_get_id_for_uuid(uuid);
}

void quick_launch_single_click_set_app(ButtonId button, AppInstallId app_id) {
  QuickLaunchPreference pref = (QuickLaunchPreference){
    .enabled = true,
  };
  app_install_get_uuid_for_install_id(app_id, &pref.uuid);

  const char *key = nullptr;
  switch (button) {
    case BUTTON_ID_UP:
      key = PREF_KEY_QUICK_LAUNCH_SINGLE_CLICK_UP;
      break;
    case BUTTON_ID_DOWN:
      key = PREF_KEY_QUICK_LAUNCH_SINGLE_CLICK_DOWN;
      break;
    default:
      PBL_ASSERTN(0); // Should not reach here: invalid button id
      break;
  }
  prv_pref_set(key, &pref, sizeof(pref));
}

void quick_launch_single_click_set_enabled(ButtonId button, bool enabled) {
  QuickLaunchPreference pref;

  const char *key = nullptr;
  switch (button) {
    case BUTTON_ID_UP:
      pref = s_quick_launch_single_click_up;
      key = PREF_KEY_QUICK_LAUNCH_SINGLE_CLICK_UP;
      break;
    case BUTTON_ID_DOWN:
      pref = s_quick_launch_single_click_down;
      key = PREF_KEY_QUICK_LAUNCH_SINGLE_CLICK_DOWN;
      break;
    default:
      PBL_ASSERTN(0); // Should not reach here: invalid button id
      break;
  }
  pref.enabled = enabled;
  prv_pref_set(key, &pref, sizeof(pref));
}

bool quick_launch_combo_back_up_is_enabled(void) {
  return s_quick_launch_combo_back_up.enabled;
}

AppInstallId quick_launch_combo_back_up_get_app(void) {
  return app_install_get_id_for_uuid(&s_quick_launch_combo_back_up.uuid);
}

bool quick_launch_combo_up_down_is_enabled(void) {
  return s_quick_launch_combo_up_down.enabled;
}

AppInstallId quick_launch_combo_up_down_get_app(void) {
  return app_install_get_id_for_uuid(&s_quick_launch_combo_up_down.uuid);
}

void watchface_set_default_install_id(AppInstallId app_id) {
  Uuid uuid;
  app_install_get_uuid_for_install_id(app_id, &uuid);
  prv_pref_set(PREF_KEY_DEFAULT_WATCHFACE, &uuid, sizeof(uuid));
}

static bool prv_set_default_any_watchface_enumerate_callback(AppInstallEntry *entry, void *data) {
  if (!app_install_entry_is_watchface(entry) || app_install_entry_is_hidden(entry)) {
    return true; // continue search
  }

  watchface_set_default_install_id(entry->install_id);
  return false;
}

AppInstallId watchface_get_default_install_id(void) {
  AppInstallId app_id = app_install_get_id_for_uuid(&s_default_watchface);
  AppInstallEntry entry;
  if (app_id == INSTALL_ID_INVALID || !app_install_get_entry_for_install_id(app_id, &entry) ||
      !app_install_entry_is_watchface(&entry)) {
    app_install_enumerate_entries(prv_set_default_any_watchface_enumerate_callback, nullptr);
    app_id = app_install_get_id_for_uuid(&s_default_watchface);
  }
  return app_id;
}

void system_theme_set_content_size(PreferredContentSize content_size) {
  if (content_size >= NumPreferredContentSizes) {
    PBL_LOG_WRN("Ignoring attempt to set content size to invalid size %d", content_size);
    return;
  }
  const uint8_t content_size_uint = content_size;
  prv_pref_set(PREF_KEY_SYSTEM_TEXT_SIZE, &content_size_uint, sizeof(content_size_uint));

  // Watch-side sets bypass the blob-db path, so publish to the subscribed UI here too.
  pbl_wire_publish(&prefs_chan, (void *)PREF_KEY_SYSTEM_TEXT_SIZE);
}

PreferredContentSize system_theme_get_content_size(void) {
  return system_theme_convert_host_content_size_to_runtime_platform(
      (PreferredContentSize)s_system_text_size);
}

bool shell_prefs_get_language_english(void) {
  return s_language_english;
}

void shell_prefs_set_language_english(bool english) {
  prv_pref_set(PREF_KEY_LANG_ENGLISH, &english, sizeof(english));
}

ShellLanguage shell_prefs_get_language(void) {
  if (s_language >= ShellLanguageCount) {
    return ShellLanguageInstalledPack;
  }

  return (ShellLanguage)s_language;
}

uint32_t shell_prefs_get_language_resource_id(void) {
  const uint8_t slot = shell_language_pack_slot(shell_prefs_get_language());
  return language_pack_resource_id(slot, RESOURCE_ID_STRINGS, RESOURCE_ID_STRINGS);
}

void shell_prefs_set_language(ShellLanguage language) {
  uint8_t language_value = language;
  if (language >= ShellLanguageCount) {
    language_value = ShellLanguageInstalledPack;
  }

  // The handler applies the English flag and the resource
  prv_pref_set(PREF_KEY_LANGUAGE, &language_value, sizeof(language_value));
}

static void prv_activity_pref_set(void) {
  prv_pref_set(PREF_KEY_ACTIVITY_PREFERENCES, &s_activity_preferences,
               sizeof(s_activity_preferences));
}

time_t activity_prefs_get_activation_time(void) {
  if (s_activity_activation_timestamp == 0) {
    return 0;
  }
  return pbl_time_from_low32(s_activity_activation_timestamp, pbl_realtime());
}

void activity_prefs_set_activated(void) {
  if (s_activity_activation_timestamp == 0) {
    s_activity_activation_timestamp = pbl_realtime();
    prv_pref_set(PREF_KEY_ACTIVITY_ACTIVATED_TIMESTAMP, &s_activity_activation_timestamp,
                 sizeof(s_activity_activation_timestamp));
  }
}

bool activity_prefs_has_activation_delay_insight_fired(ActivationDelayInsightType type) {
  return (s_activity_activation_delay_insight & (1 << type));
}

void activity_prefs_set_activation_delay_insight_fired(ActivationDelayInsightType type) {
  s_activity_activation_delay_insight |= (1 << type);
  prv_pref_set(PREF_KEY_ACTIVITY_ACTIVATION_DELAY_INSIGHT, &s_activity_activation_delay_insight,
               sizeof(s_activity_activation_delay_insight));
}

uint8_t activity_prefs_get_health_app_opened_version(void) {
  return s_activity_prefs_health_app_opened;
}

void activity_prefs_set_health_app_opened_version(uint8_t version) {
  if (s_activity_prefs_health_app_opened != version) {
    s_activity_prefs_health_app_opened = version;
    prv_pref_set(PREF_KEY_ACTIVITY_HEALTH_APP_OPENED, &s_activity_prefs_health_app_opened,
                 sizeof(s_activity_prefs_health_app_opened));
  }
}

uint8_t activity_prefs_get_workout_app_opened_version(void) {
  return s_activity_prefs_workout_app_opened;
}

void activity_prefs_set_workout_app_opened_version(uint8_t version) {
  if (s_activity_prefs_workout_app_opened != version) {
    s_activity_prefs_workout_app_opened = version;
    prv_pref_set(PREF_KEY_ACTIVITY_WORKOUT_APP_OPENED, &s_activity_prefs_workout_app_opened,
                 sizeof(s_activity_prefs_workout_app_opened));
  }
}

bool activity_prefs_activity_insights_are_enabled(void) {
  return s_activity_preferences.activity_insights_enabled;
}

void activity_prefs_activity_insights_set_enabled(bool enable) {
  s_activity_preferences.activity_insights_enabled = enable;
  prv_activity_pref_set();
}

bool activity_prefs_sleep_insights_are_enabled(void) {
  return s_activity_preferences.sleep_insights_enabled;
}

void activity_prefs_sleep_insights_set_enabled(bool enable) {
  s_activity_preferences.sleep_insights_enabled = enable;
  prv_activity_pref_set();
}

bool activity_prefs_tracking_is_enabled(void) {
  return s_activity_preferences.tracking_enabled;
}

ActivitySleepAlgorithm activity_prefs_get_sleep_algorithm(void) {
  return s_activity_sleep_algorithm;
}

void activity_prefs_set_sleep_algorithm(ActivitySleepAlgorithm algorithm) {
  if ((algorithm < ActivitySleepAlgorithmCount) &&
      (s_activity_sleep_algorithm != (uint8_t)algorithm)) {
    uint8_t value = algorithm;
    prv_pref_set(PREF_KEY_ACTIVITY_SLEEP_ALGORITHM, &value, sizeof(value));
  }
}

ActivityInsightsStyle activity_prefs_get_insights_style(void) {
  if (s_activity_insights_style >= ActivityInsightsStyleCount) {
    return ActivityInsightsStyle_Standard;
  }
  return (ActivityInsightsStyle)s_activity_insights_style;
}

void activity_prefs_set_insights_style(ActivityInsightsStyle style) {
  if ((style < ActivityInsightsStyleCount) && (s_activity_insights_style != (uint8_t)style)) {
    uint8_t value = style;
    prv_pref_set(PREF_KEY_ACTIVITY_INSIGHTS_STYLE, &value, sizeof(value));
  }
}

uint16_t activity_prefs_get_activity_summary_minute(void) {
  if (s_activity_summary_minute >= PBL_MIN_PER_DAY) {
    return ACTIVITY_DEFAULT_SUMMARY_MINUTE;
  }
  return s_activity_summary_minute;
}

void activity_prefs_set_activity_summary_minute(uint16_t minute) {
  if ((minute < PBL_MIN_PER_DAY) && (s_activity_summary_minute != minute)) {
    prv_pref_set(PREF_KEY_ACTIVITY_SUMMARY_MINUTE, &minute, sizeof(minute));
  }
}

void activity_prefs_tracking_set_enabled(bool enable) {
  s_activity_preferences.tracking_enabled = enable;
  prv_activity_pref_set();
}

void activity_prefs_set_height_mm(uint16_t height_mm) {
  s_activity_preferences.height_mm = height_mm;
  prv_activity_pref_set();
}

uint16_t activity_prefs_get_height_mm(void) {
  return s_activity_preferences.height_mm;
}

void activity_prefs_set_weight_dag(uint16_t weight_dag) {
  s_activity_preferences.weight_dag = weight_dag;
  prv_activity_pref_set();
}

uint16_t activity_prefs_get_weight_dag(void) {
  return s_activity_preferences.weight_dag;
}

void activity_prefs_set_gender(ActivityGender gender) {
  s_activity_preferences.gender = gender;
  prv_activity_pref_set();
}

ActivityGender activity_prefs_get_gender(void) {
  return s_activity_preferences.gender;
}

void activity_prefs_set_age_years(uint8_t age_years) {
  s_activity_preferences.age_years = age_years;
  prv_activity_pref_set();
}

uint8_t activity_prefs_get_age_years(void) {
  return s_activity_preferences.age_years;
}

uint8_t activity_prefs_heart_get_resting_hr(void) {
  return s_activity_hr_preferences.resting_hr;
}

uint8_t activity_prefs_heart_get_elevated_hr(void) {
  return s_activity_hr_preferences.elevated_hr;
}

uint8_t activity_prefs_heart_get_max_hr(void) {
  return s_activity_hr_preferences.max_hr;
}

uint8_t activity_prefs_heart_get_zone1_threshold(void) {
  return s_activity_hr_preferences.zone1_threshold;
}

uint8_t activity_prefs_heart_get_zone2_threshold(void) {
  return s_activity_hr_preferences.zone2_threshold;
}

uint8_t activity_prefs_heart_get_zone3_threshold(void) {
  return s_activity_hr_preferences.zone3_threshold;
}

bool activity_prefs_heart_rate_is_enabled(void) {
  return s_activity_hrm_preferences.enabled;
}

#ifdef CONFIG_SERVICE_HRM
HRMonitoringInterval activity_prefs_get_hrm_measurement_interval(void) {
  uint8_t interval = s_activity_hrm_preferences.measurement_interval;
  if (interval >= HRMonitoringIntervalCount) {
    return HRMonitoringInterval_10Min;
  }
  return (HRMonitoringInterval)interval;
}

void activity_prefs_set_hrm_measurement_interval(HRMonitoringInterval interval) {
  if (s_activity_hrm_preferences.measurement_interval != (uint8_t)interval) {
    s_activity_hrm_preferences.measurement_interval = (uint8_t)interval;
    prv_pref_set(PREF_KEY_ACTIVITY_HRM_PREFERENCES, &s_activity_hrm_preferences,
                 sizeof(s_activity_hrm_preferences));
    hrm_manager_handle_prefs_changed();
  }
}

bool activity_prefs_hrm_activity_tracking_is_enabled(void) {
  return s_activity_hrm_preferences.activity_tracking_enabled;
}

void activity_prefs_set_hrm_activity_tracking_enabled(bool enabled) {
  if (s_activity_hrm_preferences.activity_tracking_enabled != enabled) {
    s_activity_hrm_preferences.activity_tracking_enabled = enabled;
    prv_pref_set(PREF_KEY_ACTIVITY_HRM_PREFERENCES, &s_activity_hrm_preferences,
                 sizeof(s_activity_hrm_preferences));
    hrm_manager_handle_prefs_changed();
  }
}

bool activity_prefs_spo2_is_enabled(void) {
  return s_activity_spo2_preferences.enabled;
}

// prv_pref_set runs prv_set_s_activity_spo2_preferences, which re-evaluates the sensor; writing
// the key also syncs it to the phone.
static void prv_activity_spo2_prefs_store(void) {
  prv_pref_set(PREF_KEY_ACTIVITY_SPO2_PREFERENCES, &s_activity_spo2_preferences,
               sizeof(s_activity_spo2_preferences));
}

void activity_prefs_set_spo2_enabled(bool enabled) {
  if (s_activity_spo2_preferences.enabled != enabled) {
    s_activity_spo2_preferences.enabled = enabled;
    prv_activity_spo2_prefs_store();
  }
}

HRMonitoringInterval activity_prefs_get_spo2_measurement_interval(void) {
  uint8_t interval = s_activity_spo2_preferences.measurement_interval;
  if (interval >= HRMonitoringIntervalCount) {
    return HRMonitoringInterval_10Min;
  }
  return (HRMonitoringInterval)interval;
}

void activity_prefs_set_spo2_measurement_interval(HRMonitoringInterval interval) {
  if (s_activity_spo2_preferences.measurement_interval != (uint8_t)interval) {
    s_activity_spo2_preferences.measurement_interval = (uint8_t)interval;
    prv_activity_spo2_prefs_store();
  }
}
#endif

void alarm_prefs_set_alarms_app_opened(uint8_t version) {
  if (s_alarms_app_opened != version) {
    s_alarms_app_opened = version;
    prv_pref_set(PREF_KEY_ALARMS_APP_OPENED, &s_alarms_app_opened, sizeof(s_alarms_app_opened));
  }
}

uint8_t alarm_prefs_get_alarms_app_opened(void) {
  return s_alarms_app_opened;
}

void timeline_prefs_set_settings_opened(uint8_t version) {
  prv_pref_set(PREF_KEY_TIMELINE_SETTINGS_OPENED, &version, sizeof(version));
}

uint8_t timeline_prefs_get_settings_opened(void) {
  return s_timeline_settings_opened;
}

void timeline_peek_prefs_set_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_TIMELINE_PEEK_ENABLED, &enabled, sizeof(enabled));
}

bool timeline_peek_prefs_get_enabled(void) {
  return s_timeline_peek_enabled;
}

void timeline_peek_prefs_set_before_time(uint16_t before_time_m) {
  prv_pref_set(PREF_KEY_TIMELINE_PEEK_BEFORE_TIME_M, &before_time_m, sizeof(before_time_m));
}

uint16_t timeline_peek_prefs_get_before_time(void) {
  return s_timeline_peek_before_time_m;
}

#if TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED
void timeline_peek_prefs_set_unsupported_face_mode(TimelinePeekUnsupportedFaceMode mode) {
  uint8_t mode_value = mode;
  prv_pref_set(PREF_KEY_TIMELINE_PEEK_WATCHFACE_FIT, &mode_value, sizeof(mode_value));
}

TimelinePeekUnsupportedFaceMode timeline_peek_prefs_get_unsupported_face_mode(void) {
  return (TimelinePeekUnsupportedFaceMode)s_timeline_peek_unsupported_face_mode;
}
#endif

bool shell_prefs_can_coredump_on_request(void) {
  return s_coredump_on_request_enabled;
}

void shell_prefs_set_coredump_on_request(bool enabled) {
  prv_pref_set(PREF_KEY_COREDUMP_ON_REQUEST, &enabled, sizeof(enabled));
}

bool shell_prefs_get_accel_shake_log_info_enabled(void) {
  return s_accel_shake_log_info_enabled;
}

void shell_prefs_set_accel_shake_log_info_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_ACCEL_SHAKE_LOG_INFO, &enabled, sizeof(enabled));
}

bool shell_prefs_get_vibe_log_info_enabled(void) {
  return s_vibe_log_info_enabled;
}

void shell_prefs_set_vibe_log_info_enabled(bool enabled) {
  prv_pref_set(PREF_KEY_VIBE_LOG_INFO, &enabled, sizeof(enabled));
}

bool shell_prefs_get_settings_dbs_compacted_v1(void) {
  return s_settings_dbs_compacted_v1;
}

void shell_prefs_set_settings_dbs_compacted_v1(bool done) {
  prv_pref_set(PREF_KEY_SETTINGS_DBS_COMPACTED_V1, &done, sizeof(done));
}

#ifdef CONFIG_APP_SCALING
LegacyAppRenderMode shell_prefs_get_legacy_app_render_mode(void) {
  return (LegacyAppRenderMode)s_legacy_app_render_mode;
}

void shell_prefs_set_legacy_app_render_mode(LegacyAppRenderMode mode) {
  uint8_t mode_value = (uint8_t)mode;
  prv_pref_set(PREF_KEY_LEGACY_APP_RENDER_MODE, &mode_value, sizeof(mode_value));
}
#endif

GColor shell_prefs_get_theme_highlight_color(void) {
#if PBL_BW
  // No accent on black and white displays: highlights invert the theme colors
  return system_theme_get_fg_color();
#else
  return s_theme_highlight_color;
#endif
}

void shell_prefs_set_theme_highlight_color(GColor color) {
  prv_pref_set(PREF_KEY_THEME_HIGHLIGHT_COLOR, &color, sizeof(GColor));
}

uint32_t shell_prefs_get_button_lock_hold_ms(void) {
  // The boot load bypasses the validating setter.
  return prv_button_lock_hold_ms_is_valid(s_button_lock_hold_ms) ? s_button_lock_hold_ms
                                                                 : BUTTON_LOCK_HOLD_MS_DEFAULT;
}

void shell_prefs_set_button_lock_hold_ms(uint32_t hold_ms) {
  prv_pref_set(PREF_KEY_BUTTON_LOCK_HOLD_MS, &hold_ms, sizeof(uint32_t));
}

ButtonLockCombo shell_prefs_get_button_lock_combo(void) {
  // The boot load bypasses the validating setter.
  return (s_button_lock_combo < ButtonLockComboCount) ? s_button_lock_combo : ButtonLockComboOff;
}

void shell_prefs_set_button_lock_combo(ButtonLockCombo combo) {
  prv_pref_set(PREF_KEY_BUTTON_LOCK_COMBO, &combo, sizeof(ButtonLockCombo));
}

uint32_t shell_prefs_get_button_lock_auto_ms(void) {
  // The boot load bypasses the validating setter.
  return prv_button_lock_auto_ms_is_valid(s_button_lock_auto_ms) ? s_button_lock_auto_ms : 0;
}

void shell_prefs_set_button_lock_auto_ms(uint32_t auto_ms) {
  prv_pref_set(PREF_KEY_BUTTON_LOCK_AUTO_MS, &auto_ms, sizeof(uint32_t));
  if (auto_ms == 0) {
    // Don't inherit a stale pause the next time auto-lock is switched on.
    shell_prefs_set_button_lock_auto_paused(false);
  }
}

bool shell_prefs_get_button_lock_auto_paused(void) {
  return s_button_lock_auto_paused;
}

void shell_prefs_set_button_lock_auto_paused(bool paused) {
  prv_pref_set(PREF_KEY_BUTTON_LOCK_AUTO_PAUSED, &paused, sizeof(bool));
}

ButtonLockAutoScope shell_prefs_get_button_lock_auto_scope(void) {
  // The boot load bypasses the validating setter.
  return (s_button_lock_auto_scope < ButtonLockAutoScopeCount) ? s_button_lock_auto_scope
                                                               : ButtonLockAutoScopeBoth;
}

void shell_prefs_set_button_lock_auto_scope(ButtonLockAutoScope scope) {
  prv_pref_set(PREF_KEY_BUTTON_LOCK_AUTO_SCOPE, &scope, sizeof(ButtonLockAutoScope));
}

bool shell_prefs_get_button_lock_auto_not_charging(void) {
  return s_button_lock_auto_not_charging;
}

void shell_prefs_set_button_lock_auto_not_charging(bool enabled) {
  prv_pref_set(PREF_KEY_BUTTON_LOCK_AUTO_NOT_CHRG, &enabled, sizeof(bool));
}

bool shell_prefs_get_menu_scroll_wrap_around_enable(void) {
  return s_menu_scroll_wrap_around;
}

void shell_prefs_set_menu_scroll_wrap_around_enable(bool enable) {
  prv_pref_set(PREF_KEY_MENU_SCROLL_WRAP_AROUND, &enable, sizeof(bool));
}

MenuScrollVibeBehavior shell_prefs_get_menu_scroll_vibe_behavior(void) {
  return s_menu_scroll_vibe_behavior;
}

static void prv_collect_settings(void) {
  PBL_ANALYTICS_SET_UNSIGNED(settings_health_tracking_enabled,
                             activity_prefs_tracking_is_enabled());
#ifdef CONFIG_SERVICE_HRM
  PBL_ANALYTICS_SET_UNSIGNED(settings_health_hrm_enabled, activity_prefs_heart_rate_is_enabled());
  PBL_ANALYTICS_SET_UNSIGNED(settings_health_hrm_measurement_interval,
                             activity_prefs_get_hrm_measurement_interval());
  PBL_ANALYTICS_SET_UNSIGNED(settings_health_hrm_activity_tracking_enabled,
                             activity_prefs_hrm_activity_tracking_is_enabled());
#endif
  PBL_ANALYTICS_SET_UNSIGNED(settings_motion_sensitivity, shell_prefs_get_motion_sensitivity());
  PBL_ANALYTICS_SET_UNSIGNED(settings_backlight_intensity_pct, backlight_get_intensity());
  PBL_ANALYTICS_SET_UNSIGNED(settings_backlight_timeout_s, backlight_get_timeout_ms() / 1000);
  PBL_ANALYTICS_SET_UNSIGNED(settings_touch_enabled, touch_is_globally_enabled());
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_settings);

bool shell_prefs_get_music_show_volume_controls(void) {
  return s_music_show_volume_controls;
}

bool shell_prefs_get_music_show_progress_bar(void) {
  return s_music_show_progress_bar;
}

bool shell_prefs_get_music_show_album_art(void) {
  return s_music_show_album_art;
}

DarkMode shell_prefs_get_dark_mode(void) {
  return (DarkMode)s_dark_mode;
}

void shell_prefs_set_dark_mode(DarkMode mode) {
  uint8_t val = (uint8_t)mode;
  prv_pref_set(PREF_KEY_DARK_MODE, &val, sizeof(val));
}

void shell_prefs_get_dark_mode_schedule(DarkModeSchedule *schedule_out) {
  if (schedule_out) {
    *schedule_out = s_dark_mode_schedule;
  }
}

void shell_prefs_set_dark_mode_schedule(const DarkModeSchedule *schedule) {
  if (schedule) {
    prv_pref_set(PREF_KEY_DARK_MODE_SCHEDULE, schedule, sizeof(*schedule));
  }
}
