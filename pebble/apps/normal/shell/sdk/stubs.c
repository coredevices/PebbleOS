/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/drivers/backlight.h>
#include <pbl/util/units.h>
#include <pbl/util/uuid.h>

#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/timeline/peek.h>
#include <pebble/shell/prefs.h>

void app_idle_timeout_start(uint32_t timeout_ms) {
}

void watchface_start_low_power(bool enable) {
}

void backlight_set_timeout_ms(uint32_t timeout_ms) {
}

#include <pebble/process_management/app_install_types.h>
void worker_preferences_set_default_worker(AppInstallId id) {
}

// Used by the alarm service to add alarm pins to the timeline
const PebbleProcessMd *alarms_app_get_info(void) {
  static const PebbleProcessMdSystem s_alarms_app_info = {
    .common =
        {
          .main_func = nullptr,
          // UUID: 67a32d95-ef69-46d4-a0b9-854cc62f97f9
          .uuid =
              {0x67, 0xa3, 0x2d, 0x95, 0xef, 0x69, 0x46, 0xd4, 0xa0, 0xb9, 0x85, 0x4c, 0xc6, 0x2f,
               0x97, 0xf9},
        },
    .name = "Alarms",
  };
  return (const PebbleProcessMd *)&s_alarms_app_info;
}

bool shell_prefs_get_stationary_enabled(void) {
  return false;
}
void language_ui_display_changed(const char *lang_name) {
}

void timeline_peek_prefs_set_enabled(bool enabled) {
}
bool timeline_peek_prefs_get_enabled(void) {
  return true;
}
void timeline_peek_prefs_set_before_time(uint16_t before_time_m) {
}
uint16_t timeline_peek_prefs_get_before_time(void) {
  return (TIMELINE_PEEK_DEFAULT_SHOW_BEFORE_TIME_S / PBL_SEC_PER_MIN);
}
#if TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED
void timeline_peek_prefs_set_unsupported_face_mode(TimelinePeekUnsupportedFaceMode mode) {
}
TimelinePeekUnsupportedFaceMode timeline_peek_prefs_get_unsupported_face_mode(void) {
  return TimelinePeekUnsupportedFaceMode_None;
}
#endif

bool workout_utils_find_ongoing_activity_session(ActivitySession *session_out) {
  return false;
}

const char *workout_utils_get_name_for_activity(ActivitySessionType type) {
  return "";
}

uint32_t workout_utils_get_tiny_icon_for_activity(ActivitySessionType type) {
  return 0;
}

uint8_t activity_prefs_heart_get_resting_hr(void) {
  return 70;
}

uint8_t activity_prefs_heart_get_elevated_hr(void) {
  return 100;
}

uint8_t activity_prefs_heart_get_max_hr(void) {
  return 190;
}

uint8_t activity_prefs_heart_get_zone1_threshold(void) {
  return 130;
}

uint8_t activity_prefs_heart_get_zone2_threshold(void) {
  return 154;
}

uint8_t activity_prefs_heart_get_zone3_threshold(void) {
  return 172;
}
