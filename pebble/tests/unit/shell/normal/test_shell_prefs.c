/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/drivers/als.h>
#include <pbl/settings/settings.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>
#include <pbl/util/uuid.h>

#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <fff.h>
#include <pbl_test.h>
#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/apps/system/toggle/quiet_time.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_insights.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/shell/normal/quick_launch.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/prefs_private.h>
#include <pebble/shell/system_theme.h>

// Declared by their users rather than in a header
void shell_prefs_init(void);
BacklightBehaviour backlight_get_behaviour(void);

// Fakes
///////////////////////////////////////////////////////////

FAKE_VOID_FUNC(prefs_sync_init);
FAKE_VOID_FUNC(tick_timer_notify);
FAKE_VOID_FUNC(language_pack_enable, bool);
FAKE_VOID_FUNC(language_pack_set_resource, uint32_t);
FAKE_VOID_FUNC(system_resource_language_changed);
FAKE_VOID_FUNC(touch_nav_set_enabled, bool);
FAKE_VOID_FUNC(touch_nav_master_changed);
FAKE_VOID_FUNC(touch_service_set_globally_enabled, bool);
FAKE_VOID_FUNC(touch_set_backlight_enabled, bool);
FAKE_VOID_FUNC(light_handle_color_prefs_changed);
FAKE_VOID_FUNC(light_set_dark_threshold, uint32_t);
FAKE_VOID_FUNC(orientation_handle_prefs_changed);
FAKE_VOID_FUNC(stationary_handle_prefs_changed);
FAKE_VOID_FUNC(accel_manager_set_motion_backlight_enabled, bool);
FAKE_VOID_FUNC(accel_manager_update_sensitivity, uint8_t);
FAKE_VOID_FUNC(timeline_peek_set_enabled, bool);
FAKE_VOID_FUNC(timeline_peek_set_show_before_time, unsigned int);
FAKE_VOID_FUNC(hrm_manager_handle_prefs_changed);
FAKE_VALUE_FUNC(bool, activity_is_initialized);
FAKE_VOID_FUNC(activity_set_enabled, bool);
FAKE_VALUE_FUNC(bool, activity_start_tracking, bool);
FAKE_VALUE_FUNC(bool, activity_stop_tracking);
FAKE_VOID_FUNC(dark_mode_updater_prefs_changed);
FAKE_VOID_FUNC(main_work_call, pbl_work_call_fn_t, void *);
FAKE_VALUE_FUNC(PreferredContentSize, system_theme_convert_host_content_size_to_runtime_platform,
                PreferredContentSize);

// App ids are the first byte of their UUID
static AppInstallId prv_app_id_for_uuid(const Uuid *uuid) {
  return uuid_is_invalid(uuid) ? INSTALL_ID_INVALID : uuid->byte0;
}

static bool prv_uuid_for_app_id(AppInstallId id, Uuid *uuid) {
  *uuid = id == INSTALL_ID_INVALID ? UUID_INVALID : (Uuid){.byte0 = (uint8_t)id};
  return true;
}

#define WATCHFACE_ID   7
#define HIDDEN_FACE_ID 8

static bool prv_get_entry(AppInstallId id, AppInstallEntry *entry) {
  *entry = (AppInstallEntry){.install_id = id};
  return id != 99;
}

static bool prv_entry_is_watchface(const AppInstallEntry *entry) {
  return entry->install_id == WATCHFACE_ID || entry->install_id == HIDDEN_FACE_ID;
}

static bool prv_entry_is_hidden(const AppInstallEntry *entry) {
  return entry->install_id == HIDDEN_FACE_ID;
}

static void prv_enumerate(AppInstallEnumerateCb cb, void *data) {
  static const AppInstallId ids[] = {3, HIDDEN_FACE_ID, WATCHFACE_ID, 9};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(ids); i++) {
    AppInstallEntry entry = {.install_id = ids[i]};
    if (!cb(&entry, data)) {
      return;
    }
  }
}

FAKE_VALUE_FUNC(AppInstallId, app_install_get_id_for_uuid, const Uuid *);
FAKE_VALUE_FUNC(bool, app_install_get_uuid_for_install_id, AppInstallId, Uuid *);
FAKE_VALUE_FUNC(bool, app_install_get_entry_for_install_id, AppInstallId, AppInstallEntry *);
FAKE_VALUE_FUNC(bool, app_install_entry_is_watchface, const AppInstallEntry *);
FAKE_VALUE_FUNC(bool, app_install_entry_is_hidden, const AppInstallEntry *);
FAKE_VOID_FUNC(app_install_enumerate_entries, AppInstallEnumerateCb, void *);

#define FAKES(FAKE)                                                \
  FAKE(prefs_sync_init)                                            \
  FAKE(tick_timer_notify)                                          \
  FAKE(language_pack_enable)                                       \
  FAKE(language_pack_set_resource)                                 \
  FAKE(system_resource_language_changed)                           \
  FAKE(touch_nav_set_enabled)                                      \
  FAKE(touch_nav_master_changed)                                   \
  FAKE(touch_service_set_globally_enabled)                         \
  FAKE(touch_set_backlight_enabled)                                \
  FAKE(light_handle_color_prefs_changed)                           \
  FAKE(light_set_dark_threshold)                                   \
  FAKE(orientation_handle_prefs_changed)                           \
  FAKE(stationary_handle_prefs_changed)                            \
  FAKE(accel_manager_set_motion_backlight_enabled)                 \
  FAKE(accel_manager_update_sensitivity)                           \
  FAKE(timeline_peek_set_enabled)                                  \
  FAKE(timeline_peek_set_show_before_time)                         \
  FAKE(hrm_manager_handle_prefs_changed)                           \
  FAKE(activity_is_initialized)                                    \
  FAKE(activity_set_enabled)                                       \
  FAKE(activity_start_tracking)                                    \
  FAKE(activity_stop_tracking)                                     \
  FAKE(dark_mode_updater_prefs_changed)                            \
  FAKE(main_work_call)                                             \
  FAKE(system_theme_convert_host_content_size_to_runtime_platform) \
  FAKE(app_install_get_id_for_uuid)                                \
  FAKE(app_install_get_uuid_for_install_id)                        \
  FAKE(app_install_get_entry_for_install_id)                       \
  FAKE(app_install_entry_is_watchface)                             \
  FAKE(app_install_entry_is_hidden)                                \
  FAKE(app_install_enumerate_entries)

// Preference changes published
static int s_num_pref_changes;
static const char *s_last_pref_key;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_test_assert(chan == &prefs_chan);
  s_num_pref_changes++;
  s_last_pref_key = data;
}

static PreferredContentSize prv_convert_size(PreferredContentSize size) {
  return size;
}

// Helpers
///////////////////////////////////////////////////////////

static void prv_store_raw(const char *key, size_t key_len, const void *value, size_t len) {
  struct pbl_settings_file file = {};
  pbl_test_assert_eq(pbl_settings_open(&file, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN), 0);
  pbl_test_assert_eq(pbl_settings_set(&file, key, key_len, value, len), 0);
  pbl_settings_close(&file);
}

static void prv_store(const char *key, const void *value, size_t len) {
  prv_store_raw(key, strlen(key) + 1, value, len);
}

static int prv_stored_len(const char *key, size_t key_len) {
  struct pbl_settings_file file = {};
  pbl_test_assert_eq(pbl_settings_open(&file, SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN), 0);
  const int len = pbl_settings_get_len(&file, key, key_len);
  pbl_settings_close(&file);
  return len;
}

static void prv_read(const char *key, void *value, size_t len) {
  pbl_test_assert(prefs_private_read_backing((const uint8_t *)key, strlen(key), value, len));
}

// What the phone does: write the backing store, then raise the blob DB event
static void prv_from_phone(const char *key, const void *value, size_t len) {
  pbl_test_assert(prefs_private_write_backing((const uint8_t *)key, strlen(key), value, len));
  PebbleBlobDBEvent event = {.db_id = BlobDBIdPrefs, .type = BlobDBEventTypeInsert};
  event.key = (uint8_t *)key;
  event.key_len = strlen(key);
  prefs_private_handle_blob_db_event(&event);
}

static uint8_t prv_read_u8(const char *key) {
  uint8_t value;
  prv_read(key, &value, sizeof(value));
  return value;
}

PBL_TEST_SETUP(shell_prefs) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  fake_rtc_init(0, 1420113600);
  system_theme_convert_host_content_size_to_runtime_platform_fake.custom_fake = prv_convert_size;
  app_install_get_id_for_uuid_fake.custom_fake = prv_app_id_for_uuid;
  app_install_get_uuid_for_install_id_fake.custom_fake = prv_uuid_for_app_id;
  app_install_get_entry_for_install_id_fake.custom_fake = prv_get_entry;
  app_install_entry_is_watchface_fake.custom_fake = prv_entry_is_watchface;
  app_install_entry_is_hidden_fake.custom_fake = prv_entry_is_hidden;
  app_install_enumerate_entries_fake.custom_fake = prv_enumerate;
  s_num_pref_changes = 0;
  s_last_pref_key = nullptr;
}

PBL_TEST_TEARDOWN(shell_prefs) {
  fake_sys_work_callbacks_cleanup();
}

// Clock and units
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, clock_24h_fires_a_tick_on_change) {
  shell_prefs_set_clock_24h_style(false);
  tick_timer_notify_fake.call_count = 0;

  shell_prefs_set_clock_24h_style(true);
  pbl_test_assert(shell_prefs_get_clock_24h_style());
  pbl_test_assert_eq(tick_timer_notify_fake.call_count, 1);

  bool stored;
  prv_read("clock24h", &stored, sizeof(stored));
  pbl_test_assert(stored);

  // no change, no tick
  shell_prefs_set_clock_24h_style(true);
  pbl_test_assert_eq(tick_timer_notify_fake.call_count, 1);
}

PBL_TEST(shell_prefs, clock_sources) {
  shell_prefs_set_timezone_source_manual(true);
  pbl_test_assert(shell_prefs_is_timezone_source_manual());
  shell_prefs_set_timezone_source_manual(false);
  pbl_test_assert(!shell_prefs_is_timezone_source_manual());

  shell_prefs_set_time_source_manual(true);
  pbl_test_assert(shell_prefs_is_time_source_manual());
  shell_prefs_set_time_source_manual(false);
  pbl_test_assert(!shell_prefs_is_time_source_manual());

  shell_prefs_set_automatic_timezone_id(321);
  pbl_test_assert_eq(shell_prefs_get_automatic_timezone_id(), 321);
  int16_t id;
  prv_read("automaticTimezoneID", &id, sizeof(id));
  pbl_test_assert_eq(id, 321);
}

PBL_TEST(shell_prefs, units_follow_distance) {
  shell_prefs_set_units_distance(UnitsDistance_Miles);
  pbl_test_assert_eq(shell_prefs_get_units_distance(), UnitsDistance_Miles);
  pbl_test_assert_eq(shell_prefs_get_units_wind(), UnitsWind_Mph);
  pbl_test_assert_eq(shell_prefs_get_units_temperature(), UnitsTemperature_Fahrenheit);

  shell_prefs_set_units_distance(UnitsDistance_KM);
  pbl_test_assert_eq(shell_prefs_get_units_wind(), UnitsWind_KmH);
  pbl_test_assert_eq(shell_prefs_get_units_temperature(), UnitsTemperature_Celsius);

  // explicit units win over the distance
  const uint8_t wind = UnitsWind_Knots;
  prv_from_phone("unitsWind", &wind, 1);
  const uint8_t temperature = UnitsTemperature_Fahrenheit;
  prv_from_phone("unitsTemperature", &temperature, 1);
  pbl_test_assert_eq(shell_prefs_get_units_wind(), UnitsWind_Knots);
  pbl_test_assert_eq(shell_prefs_get_units_temperature(), UnitsTemperature_Fahrenheit);
}

PBL_TEST(shell_prefs, invalid_units_from_phone) {
  const uint8_t bad = 0xF0;
  prv_from_phone("unitsDistance", &bad, 1);
  pbl_test_assert_eq(shell_prefs_get_units_distance(), UnitsDistance_Miles);
  // the default is written back
  pbl_test_assert_eq(prv_read_u8("unitsDistance"), UnitsDistance_Miles);

  prv_from_phone("unitsWind", &bad, 1);
  pbl_test_assert_eq(prv_read_u8("unitsWind"), UnitsWind_FromDistance);
  prv_from_phone("unitsTemperature", &bad, 1);
  pbl_test_assert_eq(prv_read_u8("unitsTemperature"), UnitsTemperature_FromDistance);

  // UI is told about each change
  pbl_test_assert_str_eq(s_last_pref_key, "unitsTemperature");
}

PBL_TEST(shell_prefs, invalid_set_stores_the_default) {
  shell_prefs_set_units_distance(UnitsDistance_KM);
  shell_prefs_set_units_distance(UnitsDistanceCount);
  pbl_test_assert_eq(shell_prefs_get_units_distance(), UnitsDistance_Miles);
  pbl_test_assert_eq(prv_read_u8("unitsDistance"), UnitsDistance_Miles);
}

// Backlight
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, backlight_basics) {
  backlight_set_enabled(true);
  backlight_set_ambient_sensor_enabled(true);
  pbl_test_assert_eq(backlight_get_behaviour(), BacklightBehaviour_Auto);
  backlight_set_ambient_sensor_enabled(false);
  pbl_test_assert(!backlight_is_ambient_sensor_enabled());
  pbl_test_assert_eq(backlight_get_behaviour(), BacklightBehaviour_On);
  backlight_set_enabled(false);
  pbl_test_assert(!backlight_is_enabled());
  pbl_test_assert_eq(backlight_get_behaviour(), BacklightBehaviour_Off);

  backlight_set_timeout_ms(1234);
  pbl_test_assert_eq(backlight_get_timeout_ms(), 1234);
  backlight_set_intensity(42);
  pbl_test_assert_eq(backlight_get_intensity(), 42);
  pbl_test_assert_panic(backlight_set_intensity(0));

  backlight_set_motion_enabled(false);
  pbl_test_assert(!backlight_is_motion_enabled());
  pbl_test_assert_eq(accel_manager_set_motion_backlight_enabled_fake.arg0_val, false);

  backlight_set_touch_wake(BacklightTouchWake_Off);
  pbl_test_assert_eq(backlight_get_touch_wake(), BacklightTouchWake_Off);
  pbl_test_assert_eq(touch_set_backlight_enabled_fake.arg0_val, false);
  backlight_set_touch_wake(BacklightTouchWake_Tap);
  pbl_test_assert_eq(touch_set_backlight_enabled_fake.arg0_val, true);
}

PBL_TEST(shell_prefs, backlight_invalid_from_phone) {
  const uint32_t zero = 0;
  prv_from_phone("lightTimeoutMs", &zero, sizeof(zero));
  pbl_test_assert_eq(backlight_get_timeout_ms(), DEFAULT_BACKLIGHT_TIMEOUT_MS);

  const uint8_t too_bright = 101;
  prv_from_phone("lightIntensity", &too_bright, 1);
  pbl_test_assert_eq(backlight_get_intensity(), 25);

  backlight_set_touch_wake(BacklightTouchWake_Off);
  const uint8_t bad_wake = 9;
  prv_from_phone("lightTouch", &bad_wake, 1);
  pbl_test_assert_eq(backlight_get_touch_wake(), BacklightTouchWake_DoubleTap);
  pbl_test_assert_eq(prv_read_u8("lightTouch"), BacklightTouchWake_DoubleTap);
  pbl_test_assert_eq(touch_set_backlight_enabled_fake.arg0_val, true);

  const uint8_t bad_mode = BacklightDynamicModeCount;
  prv_from_phone("lightDynamicMode", &bad_mode, 1);
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Standard);
}

PBL_TEST(shell_prefs, backlight_color) {
  light_handle_color_prefs_changed_fake.call_count = 0;
  backlight_set_default_color(0xAB123456);
  pbl_test_assert_eq(backlight_get_default_color(), 0x123456);
  backlight_set_night_color(0xFF654321);
  pbl_test_assert_eq(backlight_get_night_color(), 0x654321);
  backlight_day_night_color_set_enabled(true);
  pbl_test_assert(backlight_day_night_color_is_enabled());
  backlight_set_sunrise_minute(5 * 60);
  backlight_set_sunset_minute(20 * 60);
  pbl_test_assert_eq(backlight_get_sunrise_minute(), 300);
  pbl_test_assert_eq(backlight_get_sunset_minute(), 1200);
  pbl_test_assert_eq(light_handle_color_prefs_changed_fake.call_count, 5);

  // junk in the top byte from the phone is masked off
  const uint32_t color = 0x77010203;
  prv_from_phone("lightColor", &color, sizeof(color));
  pbl_test_assert_eq(backlight_get_default_color(), 0x010203);

  const uint16_t bad_minute = PBL_MIN_PER_DAY;
  prv_from_phone("lightColorSunriseMinute", &bad_minute, sizeof(bad_minute));
  pbl_test_assert_eq(backlight_get_sunrise_minute(), 6 * 60);
  prv_from_phone("lightColorSunsetMinute", &bad_minute, sizeof(bad_minute));
  pbl_test_assert_eq(backlight_get_sunset_minute(), 18 * 60);
}

PBL_TEST(shell_prefs, backlight_dynamic_mode) {
  backlight_set_dynamic_mode(BacklightDynamicMode_Off);
  pbl_test_assert(!backlight_is_dynamic_intensity_enabled());
  backlight_set_dynamic_mode(BacklightDynamicMode_Dim);
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Dim);
  pbl_test_assert(backlight_is_dynamic_intensity_enabled());
  // out of range is the standard mode
  backlight_set_dynamic_mode(BacklightDynamicModeCount);
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Standard);
}

PBL_TEST(shell_prefs, backlight_presets) {
  backlight_set_enabled(false);
  backlight_set_preset(BacklightPreset_MaxBrightness);
  pbl_test_assert(backlight_is_enabled());
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_MaxBrightness);
  pbl_test_assert_eq(backlight_get_intensity(), 100);
  pbl_test_assert_eq(backlight_get_timeout_ms(), 5000);
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Off);

  backlight_set_preset(BacklightPreset_BatterySaver);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_BatterySaver);
  pbl_test_assert_eq(backlight_get_intensity(), CONFIG_BACKLIGHT_BATTERY_SAVER_INTENSITY);
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Dim);

  // drifting from the preset makes it Advanced
  backlight_set_intensity(26);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Advanced);
  backlight_set_preset(BacklightPreset_Standard);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Standard);
  backlight_set_enabled(false);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Advanced);

  // Advanced leaves the settings alone
  backlight_set_preset(BacklightPreset_Advanced);
  pbl_test_assert(!backlight_is_enabled());
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Advanced);

  // out of range is ignored
  backlight_set_preset(BacklightPresetCount);
  pbl_test_assert_eq(prv_read_u8("lightPreset"), BacklightPreset_Advanced);
}

PBL_TEST(shell_prefs, backlight_preset_from_phone) {
  backlight_set_preset(BacklightPreset_Standard);
  const uint8_t max = BacklightPreset_MaxBrightness;
  prv_from_phone("lightPreset", &max, 1);
  // applied later, from the work queue
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Advanced);
  fake_sys_work_callbacks_invoke(1);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_MaxBrightness);
  pbl_test_assert_eq(backlight_get_intensity(), 100);

  const uint8_t bad = 0x40;
  prv_from_phone("lightPreset", &bad, 1);
  pbl_test_assert_eq(prv_read_u8("lightPreset"), BacklightPreset_Advanced);
  fake_sys_work_callbacks_invoke(1);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Advanced);
}

PBL_TEST(shell_prefs, ambient_threshold) {
  backlight_set_ambient_threshold(500);
  pbl_test_assert_eq(backlight_get_ambient_threshold(), 500);
  pbl_test_assert_eq(light_set_dark_threshold_fake.arg0_val, 500);

  backlight_set_ambient_threshold(0);
  pbl_test_assert_eq(backlight_get_ambient_threshold(), 1);
  backlight_set_ambient_threshold(PBL_ALS_LEVEL_MAX + 10);
  pbl_test_assert_eq(backlight_get_ambient_threshold(), PBL_ALS_LEVEL_MAX);

  const uint32_t zero = 0;
  prv_from_phone("lightAmbientThreshold", &zero, sizeof(zero));
  pbl_test_assert_eq(backlight_get_ambient_threshold(), 1);
  const uint32_t huge = PBL_ALS_LEVEL_MAX + 1;
  prv_from_phone("lightAmbientThreshold", &huge, sizeof(huge));
  pbl_test_assert_eq(backlight_get_ambient_threshold(), PBL_ALS_LEVEL_MAX);
}

PBL_TEST(shell_prefs, motion_sensitivity) {
  shell_prefs_set_motion_sensitivity(80);
  pbl_test_assert_eq(shell_prefs_get_motion_sensitivity(), 80);
  pbl_test_assert_eq(accel_manager_update_sensitivity_fake.arg0_val, 80);
  shell_prefs_set_motion_sensitivity(200);
  pbl_test_assert_eq(shell_prefs_get_motion_sensitivity(), 50);

  const uint8_t bad = 101;
  prv_from_phone("motionSensitivity", &bad, 1);
  pbl_test_assert_eq(shell_prefs_get_motion_sensitivity(), 100);
}

// Touch
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, touch_navigation_needs_both_prefs) {
  touch_set_globally_enabled(true);
  touch_set_navigation_menu_enabled(true);
  RESET_FAKE(touch_nav_set_enabled);
  RESET_FAKE(touch_nav_master_changed);

  touch_set_globally_enabled(false);
  pbl_test_assert(!touch_is_globally_enabled());
  pbl_test_assert_eq(touch_service_set_globally_enabled_fake.arg0_val, false);
  pbl_test_assert_eq(touch_nav_set_enabled_fake.call_count, 1);
  pbl_test_assert_eq(touch_nav_set_enabled_fake.arg0_val, false);

  // the sub-pref alone does not change anything while the master is off
  touch_set_navigation_menu_enabled(false);
  pbl_test_assert(!touch_navigation_menu_is_enabled());
  pbl_test_assert_eq(touch_nav_set_enabled_fake.call_count, 1);

  // master back on with the sub-pref off: only opted-in apps follow
  touch_set_globally_enabled(true);
  pbl_test_assert_eq(touch_nav_set_enabled_fake.call_count, 1);
  pbl_test_assert_eq(touch_nav_master_changed_fake.call_count, 1);

  // setting the same value changes nothing
  touch_set_globally_enabled(true);
  pbl_test_assert_eq(touch_nav_master_changed_fake.call_count, 1);

  touch_set_navigation_menu_enabled(true);
  pbl_test_assert_eq(touch_nav_set_enabled_fake.call_count, 2);
  pbl_test_assert_eq(touch_nav_set_enabled_fake.arg0_val, true);
}

// Other prefs
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, simple_flags) {
  display_orientation_set_left(true);
  pbl_test_assert(display_orientation_is_left());
  pbl_test_assert_eq(orientation_handle_prefs_changed_fake.call_count, 1);

  shell_prefs_set_stationary_enabled(false);
  pbl_test_assert(!shell_prefs_get_stationary_enabled());
  pbl_test_assert_eq(stationary_handle_prefs_changed_fake.call_count, 1);

  shell_prefs_set_coredump_on_request(true);
  pbl_test_assert(shell_prefs_can_coredump_on_request());
  shell_prefs_set_accel_shake_log_info_enabled(true);
  pbl_test_assert(shell_prefs_get_accel_shake_log_info_enabled());
  shell_prefs_set_vibe_log_info_enabled(true);
  pbl_test_assert(shell_prefs_get_vibe_log_info_enabled());
  shell_prefs_set_vibe_log_info_enabled(false);
  pbl_test_assert(!shell_prefs_get_vibe_log_info_enabled());
  shell_prefs_set_settings_dbs_compacted_v1(true);
  pbl_test_assert(shell_prefs_get_settings_dbs_compacted_v1());

  shell_prefs_set_menu_scroll_wrap_around_enable(true);
  pbl_test_assert(shell_prefs_get_menu_scroll_wrap_around_enable());
  const MenuScrollVibeBehavior vibe = MenuScrollVibeOnLocked;
  prv_from_phone("menuScrollVibeBehavior", &vibe, sizeof(vibe));
  pbl_test_assert_eq(shell_prefs_get_menu_scroll_vibe_behavior(), MenuScrollVibeOnLocked);
  const MenuScrollVibeBehavior bad_vibe = MenuScrollVibeBehaviorsCount;
  prv_from_phone("menuScrollVibeBehavior", &bad_vibe, sizeof(bad_vibe));
  pbl_test_assert_eq(shell_prefs_get_menu_scroll_vibe_behavior(), MenuScrollNoVibe);

  pbl_test_assert(shell_prefs_get_music_show_volume_controls());
  pbl_test_assert(shell_prefs_get_music_show_progress_bar());
  pbl_test_assert(!shell_prefs_get_music_show_album_art());
  bool music = false;
  prv_from_phone("musicShowVolumeControls", &music, sizeof(music));
  pbl_test_assert(!shell_prefs_get_music_show_volume_controls());
  prv_from_phone("musicShowProgressBar", &music, sizeof(music));
  pbl_test_assert(!shell_prefs_get_music_show_progress_bar());
  music = true;
  prv_from_phone("musicShowAlbumArt", &music, sizeof(music));
  pbl_test_assert(shell_prefs_get_music_show_album_art());

  shell_prefs_set_legacy_app_render_mode(LegacyAppRenderMode_ScalingBilinear);
  pbl_test_assert_eq(shell_prefs_get_legacy_app_render_mode(), LegacyAppRenderMode_ScalingBilinear);
  const uint8_t bad_mode = LegacyAppRenderModeCount;
  prv_from_phone("legacyAppRenderMode", &bad_mode, 1);
  pbl_test_assert_eq(shell_prefs_get_legacy_app_render_mode(), LegacyAppRenderMode_ScalingNearest);
}

PBL_TEST(shell_prefs, theme_highlight_color) {
  shell_prefs_set_theme_highlight_color(GColorShockingPink);
  pbl_test_assert(gcolor_equal(shell_prefs_get_theme_highlight_color(), GColorShockingPink));
  shell_prefs_set_theme_highlight_color(GColorClear);
  pbl_test_assert_eq(shell_prefs_get_theme_highlight_color().argb, GColorClear.argb);

  const GColor bad = GColorDarkGreen;
  prv_from_phone("themeHighlightColor", &bad, sizeof(bad));
  pbl_test_assert(gcolor_equal(shell_prefs_get_theme_highlight_color(), GColorVividCerulean));
}

PBL_TEST(shell_prefs, dark_mode) {
  shell_prefs_set_dark_mode(DarkModeOn);
  pbl_test_assert_eq(shell_prefs_get_dark_mode(), DarkModeOn);
  pbl_test_assert_eq(dark_mode_updater_prefs_changed_fake.call_count, 1);

  const DarkModeSchedule schedule = {.from_hour = 22, .from_minute = 15, .to_hour = 6};
  shell_prefs_set_dark_mode_schedule(&schedule);
  shell_prefs_set_dark_mode_schedule(NULL);
  DarkModeSchedule out;
  shell_prefs_get_dark_mode_schedule(&out);
  shell_prefs_get_dark_mode_schedule(NULL);
  pbl_test_assert_mem_eq(&out, &schedule, sizeof(out));

  const DarkModeSchedule bad = {.from_hour = 24};
  prv_from_phone("darkModeSchedule", &bad, sizeof(bad));
  shell_prefs_get_dark_mode_schedule(&out);
  pbl_test_assert_eq(out.from_hour, 19);
  pbl_test_assert_eq(out.to_hour, 7);
}

PBL_TEST(shell_prefs, content_size) {
  system_theme_set_content_size(PreferredContentSizeLarge);
  pbl_test_assert_eq(system_theme_get_content_size(), PreferredContentSizeLarge);
  pbl_test_assert_str_eq(s_last_pref_key, "systemTextSize");

  s_num_pref_changes = 0;
  system_theme_set_content_size(NumPreferredContentSizes);
  pbl_test_assert_eq(system_theme_get_content_size(), PreferredContentSizeLarge);
  pbl_test_assert_eq(s_num_pref_changes, 0);

  // the legacy text style is stored as is
  const uint8_t style = 2;
  prv_from_phone("textStyle", &style, 1);
  pbl_test_assert_eq(prv_read_u8("textStyle"), 2);
}

PBL_TEST(shell_prefs, language) {
  shell_prefs_set_language(ShellLanguagePack2);
  pbl_test_assert_eq(shell_prefs_get_language(), ShellLanguagePack2);
  pbl_test_assert(!shell_prefs_get_language_english());
  pbl_test_assert_eq(language_pack_set_resource_fake.call_count, 1);
  pbl_test_assert_eq(language_pack_set_resource_fake.arg0_val,
                     shell_prefs_get_language_resource_id());

  shell_prefs_set_language(ShellLanguageEnglish);
  pbl_test_assert(shell_prefs_get_language_english());
  bool english;
  prv_read("langEnglish", &english, sizeof(english));
  pbl_test_assert(english);
  // the English flag is stored without its handler
  pbl_test_assert_eq(language_pack_enable_fake.call_count, 0);

  shell_prefs_set_language(ShellLanguageCount);
  pbl_test_assert_eq(shell_prefs_get_language(), ShellLanguageInstalledPack);

  const uint8_t bad = 77;
  prv_from_phone("language", &bad, 1);
  pbl_test_assert_eq(shell_prefs_get_language(), ShellLanguageInstalledPack);
}

PBL_TEST(shell_prefs, language_english) {
  shell_prefs_set_language_english(true);
  pbl_test_assert(shell_prefs_get_language_english());
  pbl_test_assert_eq(language_pack_enable_fake.arg0_val, false);
  shell_prefs_set_language_english(false);
  pbl_test_assert(!shell_prefs_get_language_english());
  pbl_test_assert_eq(language_pack_enable_fake.arg0_val, true);
  pbl_test_assert_eq(system_resource_language_changed_fake.call_count, 2);
}

// Apps
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, quick_launch_buttons) {
  static const ButtonId buttons[] = {
    BUTTON_ID_UP, BUTTON_ID_DOWN, BUTTON_ID_SELECT, BUTTON_ID_BACK
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(buttons); i++) {
    quick_launch_set_app(buttons[i], 10 + i);
    pbl_test_assert(quick_launch_is_enabled(buttons[i]));
    pbl_test_assert_eq(quick_launch_get_app(buttons[i]), 10 + i);
    quick_launch_set_enabled(buttons[i], false);
    pbl_test_assert(!quick_launch_is_enabled(buttons[i]));
    pbl_test_assert_eq(quick_launch_get_app(buttons[i]), 10 + i);
    quick_launch_set_enabled(buttons[i], true);
    pbl_test_assert(quick_launch_is_enabled(buttons[i]));
  }
  pbl_test_assert(!quick_launch_is_enabled(NUM_BUTTONS));

  // an invalid app cannot be enabled
  quick_launch_set_app(BUTTON_ID_UP, INSTALL_ID_INVALID);
  pbl_test_assert(!quick_launch_is_enabled(BUTTON_ID_UP));

  quick_launch_set_quick_launch_setup_opened(2);
  pbl_test_assert_eq(quick_launch_get_quick_launch_setup_opened(), 2);
  quick_launch_set_quick_launch_setup_opened(2);
  pbl_test_assert_eq(prv_read_u8("qlSetupOpened"), 2);
}

PBL_TEST(shell_prefs, quick_launch_single_clicks_and_combos) {
  quick_launch_single_click_set_app(BUTTON_ID_UP, 21);
  quick_launch_single_click_set_app(BUTTON_ID_DOWN, 22);
  pbl_test_assert_eq(quick_launch_single_click_get_app(BUTTON_ID_UP), 21);
  pbl_test_assert_eq(quick_launch_single_click_get_app(BUTTON_ID_DOWN), 22);
  quick_launch_single_click_set_enabled(BUTTON_ID_UP, false);
  quick_launch_single_click_set_enabled(BUTTON_ID_DOWN, false);
  pbl_test_assert(!quick_launch_single_click_is_enabled(BUTTON_ID_UP));
  pbl_test_assert(!quick_launch_single_click_is_enabled(BUTTON_ID_DOWN));
  quick_launch_single_click_set_enabled(BUTTON_ID_DOWN, true);
  pbl_test_assert(quick_launch_single_click_is_enabled(BUTTON_ID_DOWN));
  pbl_test_assert(!quick_launch_single_click_is_enabled(BUTTON_ID_SELECT));
  pbl_test_assert_panic(quick_launch_single_click_get_app(BUTTON_ID_BACK));

  // combos are off until the phone sets them
  pbl_test_assert(!quick_launch_combo_back_up_is_enabled());
  pbl_test_assert_eq(quick_launch_combo_back_up_get_app(), INSTALL_ID_INVALID);
  pbl_test_assert(!quick_launch_combo_up_down_is_enabled());
  pbl_test_assert_eq(quick_launch_combo_up_down_get_app(), INSTALL_ID_INVALID);
}

PBL_TEST(shell_prefs, default_worker_and_watchface) {
  worker_preferences_set_default_worker(5);
  pbl_test_assert_eq(worker_preferences_get_default_worker(), 5);

  watchface_set_default_install_id(WATCHFACE_ID);
  pbl_test_assert_eq(watchface_get_default_install_id(), WATCHFACE_ID);
  pbl_test_assert_eq(app_install_enumerate_entries_fake.call_count, 0);

  // not a watchface anymore: the first visible watchface takes over
  watchface_set_default_install_id(3);
  pbl_test_assert_eq(watchface_get_default_install_id(), WATCHFACE_ID);
  pbl_test_assert_eq(app_install_enumerate_entries_fake.call_count, 1);

  // uninstalled
  watchface_set_default_install_id(99);
  pbl_test_assert_eq(watchface_get_default_install_id(), WATCHFACE_ID);
}

// Activity
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, activity_profile) {
  activity_is_initialized_fake.return_val = true;
  activity_prefs_tracking_set_enabled(true);
  pbl_test_assert(activity_prefs_tracking_is_enabled());
  pbl_test_assert_eq(activity_set_enabled_fake.arg0_val, true);
  pbl_test_assert_eq(activity_start_tracking_fake.call_count, 1);

  activity_prefs_set_height_mm(1800);
  activity_prefs_set_weight_dag(8000);
  activity_prefs_set_gender(ActivityGenderMale);
  activity_prefs_set_age_years(44);
  pbl_test_assert_eq(activity_prefs_get_height_mm(), 1800);
  pbl_test_assert_eq(activity_prefs_get_weight_dag(), 8000);
  pbl_test_assert_eq(activity_prefs_get_gender(), ActivityGenderMale);
  pbl_test_assert_eq(activity_prefs_get_age_years(), 44);

  activity_prefs_activity_insights_set_enabled(true);
  pbl_test_assert(activity_prefs_activity_insights_are_enabled());
  activity_prefs_sleep_insights_set_enabled(true);
  pbl_test_assert(activity_prefs_sleep_insights_are_enabled());

  activity_prefs_tracking_set_enabled(false);
  pbl_test_assert_eq(activity_stop_tracking_fake.call_count, 1);

  // invalid values from the phone are replaced with the defaults and written back
  const ActivitySettings bad = {.gender = 7};
  prv_from_phone("activityPreferences", &bad, sizeof(bad));
  pbl_test_assert_eq(activity_prefs_get_height_mm(), ACTIVITY_DEFAULT_HEIGHT_MM);
  pbl_test_assert_eq(activity_prefs_get_weight_dag(), ACTIVITY_DEFAULT_WEIGHT_DAG);
  pbl_test_assert_eq(activity_prefs_get_gender(), ACTIVITY_DEFAULT_GENDER);
  pbl_test_assert_eq(activity_prefs_get_age_years(), ACTIVITY_DEFAULT_AGE_YEARS);
  ActivitySettings stored;
  prv_read("activityPreferences", &stored, sizeof(stored));
  pbl_test_assert_eq(stored.height_mm, ACTIVITY_DEFAULT_HEIGHT_MM);
}

PBL_TEST(shell_prefs, activity_markers) {
  activity_prefs_set_activated();
  pbl_test_assert_eq(activity_prefs_get_activation_time(), 1420113600);
  // only the first activation counts
  fake_rtc_increment_time(100);
  activity_prefs_set_activated();
  pbl_test_assert_eq(activity_prefs_get_activation_time(), 1420113600);

  activity_prefs_set_activation_delay_insight_fired(ActivationDelayInsightType_Day4);
  pbl_test_assert(
      activity_prefs_has_activation_delay_insight_fired(ActivationDelayInsightType_Day4));

  activity_prefs_set_health_app_opened_version(2);
  activity_prefs_set_health_app_opened_version(2);
  pbl_test_assert_eq(activity_prefs_get_health_app_opened_version(), 2);
  activity_prefs_set_workout_app_opened_version(3);
  activity_prefs_set_workout_app_opened_version(3);
  pbl_test_assert_eq(activity_prefs_get_workout_app_opened_version(), 3);
  alarm_prefs_set_alarms_app_opened(4);
  alarm_prefs_set_alarms_app_opened(4);
  pbl_test_assert_eq(alarm_prefs_get_alarms_app_opened(), 4);
  timeline_prefs_set_settings_opened(5);
  pbl_test_assert_eq(timeline_prefs_get_settings_opened(), 5);
}

PBL_TEST(shell_prefs, recent_workouts) {
  pbl_test_assert_eq(activity_prefs_get_recent_workout(0), ActivitySessionType_None);

  activity_prefs_add_recent_workout(ActivitySessionType_Swimming);
  activity_prefs_add_recent_workout(ActivitySessionType_Run);
  activity_prefs_add_recent_workout(ActivitySessionType_Pickleball);
  activity_prefs_add_recent_workout(ActivitySessionType_Swimming);
  activity_prefs_add_recent_workout(ActivitySessionType_Swimming);

  // They survive a restart
  shell_prefs_init();
  pbl_test_assert_eq(activity_prefs_get_recent_workout(0), ActivitySessionType_Swimming);
  pbl_test_assert_eq(activity_prefs_get_recent_workout(1), ActivitySessionType_Pickleball);
  pbl_test_assert_eq(activity_prefs_get_recent_workout(2), ActivitySessionType_Run);
  pbl_test_assert_eq(activity_prefs_get_recent_workout(3), ActivitySessionType_None);

  // Full: the oldest makes room
  for (int i = 0; i < ACTIVITY_NUM_RECENT_WORKOUTS + 2; i++) {
    activity_prefs_add_recent_workout(100 + i);
  }
  pbl_test_assert_eq(activity_prefs_get_recent_workout(0), 101 + ACTIVITY_NUM_RECENT_WORKOUTS);
  pbl_test_assert_eq(activity_prefs_get_recent_workout(ACTIVITY_NUM_RECENT_WORKOUTS - 1), 102);
  pbl_test_assert_eq(activity_prefs_get_recent_workout(ACTIVITY_NUM_RECENT_WORKOUTS),
                     ActivitySessionType_None);
}

PBL_TEST(shell_prefs, activity_algorithm_style_and_summary) {
  activity_prefs_set_sleep_algorithm(ActivitySleepAlgorithm_Kraepelin);
  pbl_test_assert_eq(activity_prefs_get_sleep_algorithm(), ActivitySleepAlgorithm_Kraepelin);
  activity_prefs_set_sleep_algorithm(ActivitySleepAlgorithmCount);
  pbl_test_assert_eq(activity_prefs_get_sleep_algorithm(), ActivitySleepAlgorithm_Kraepelin);
  const uint8_t bad_algorithm = 9;
  prv_from_phone("activitySleepAlgorithm", &bad_algorithm, 1);
  pbl_test_assert_eq(activity_prefs_get_sleep_algorithm(), ActivitySleepAlgorithm_VanHees);
  pbl_test_assert_eq(prv_read_u8("activitySleepAlgorithm"), ActivitySleepAlgorithm_VanHees);

  activity_prefs_set_insights_style(ActivityInsightsStyle_Playful);
  pbl_test_assert_eq(activity_prefs_get_insights_style(), ActivityInsightsStyle_Playful);
  // an unknown style from the phone is kept but reads as the standard one
  const uint8_t new_style = 9;
  prv_from_phone("activityInsightsStyle", &new_style, 1);
  pbl_test_assert_eq(activity_prefs_get_insights_style(), ActivityInsightsStyle_Standard);
  pbl_test_assert_eq(prv_read_u8("activityInsightsStyle"), 9);

  activity_prefs_set_activity_summary_minute(7 * 60);
  pbl_test_assert_eq(activity_prefs_get_activity_summary_minute(), 7 * 60);
  activity_prefs_set_activity_summary_minute(PBL_MIN_PER_DAY);
  pbl_test_assert_eq(activity_prefs_get_activity_summary_minute(), 7 * 60);
  const uint16_t bad_minute = 5000;
  prv_from_phone("activitySummaryMinute", &bad_minute, sizeof(bad_minute));
  pbl_test_assert_eq(activity_prefs_get_activity_summary_minute(), ACTIVITY_DEFAULT_SUMMARY_MINUTE);
}

PBL_TEST(shell_prefs, heart_rate) {
  const HeartRatePreferences hr = {
    .resting_hr = 60,
    .elevated_hr = 90,
    .max_hr = 190,
    .zone1_threshold = 120,
    .zone2_threshold = 140,
    .zone3_threshold = 160,
  };
  prv_from_phone("heartRatePreferences", &hr, sizeof(hr));
  pbl_test_assert_eq(activity_prefs_heart_get_resting_hr(), 60);
  pbl_test_assert_eq(activity_prefs_heart_get_elevated_hr(), 90);
  pbl_test_assert_eq(activity_prefs_heart_get_max_hr(), 190);
  pbl_test_assert_eq(activity_prefs_heart_get_zone1_threshold(), 120);
  pbl_test_assert_eq(activity_prefs_heart_get_zone2_threshold(), 140);
  pbl_test_assert_eq(activity_prefs_heart_get_zone3_threshold(), 160);

  // out of order values are replaced with the defaults
  const HeartRatePreferences defaults = ACTIVITY_HEART_RATE_DEFAULT_PREFERENCES;
  HeartRatePreferences bad = hr;
  bad.resting_hr = 100;
  prv_from_phone("heartRatePreferences", &bad, sizeof(bad));
  pbl_test_assert_eq(activity_prefs_heart_get_resting_hr(), defaults.resting_hr);
  HeartRatePreferences stored;
  prv_read("heartRatePreferences", &stored, sizeof(stored));
  pbl_test_assert_mem_eq(&stored, &defaults, sizeof(stored));

  prv_from_phone("heartRatePreferences", &hr, sizeof(hr));
  bad = hr;
  bad.zone1_threshold = 150;
  prv_from_phone("heartRatePreferences", &bad, sizeof(bad));
  pbl_test_assert_eq(activity_prefs_heart_get_zone1_threshold(), defaults.zone1_threshold);
}

PBL_TEST(shell_prefs, hrm_and_spo2) {
  activity_prefs_set_hrm_measurement_interval(HRMonitoringInterval_30Min);
  pbl_test_assert_eq(activity_prefs_get_hrm_measurement_interval(), HRMonitoringInterval_30Min);
  const int calls = hrm_manager_handle_prefs_changed_fake.call_count;
  activity_prefs_set_hrm_measurement_interval(HRMonitoringInterval_30Min);
  pbl_test_assert_eq(hrm_manager_handle_prefs_changed_fake.call_count, calls);
  activity_prefs_set_hrm_activity_tracking_enabled(true);
  activity_prefs_set_hrm_activity_tracking_enabled(true);
  pbl_test_assert(activity_prefs_hrm_activity_tracking_is_enabled());

  const ActivityHRMSettings bad_hrm = {.enabled = false, .measurement_interval = 200};
  prv_from_phone("hrmPreferences", &bad_hrm, sizeof(bad_hrm));
  pbl_test_assert(!activity_prefs_heart_rate_is_enabled());
  pbl_test_assert_eq(activity_prefs_get_hrm_measurement_interval(), HRMonitoringInterval_10Min);

  activity_prefs_set_spo2_enabled(true);
  activity_prefs_set_spo2_enabled(true);
  pbl_test_assert(activity_prefs_spo2_is_enabled());
  activity_prefs_set_spo2_measurement_interval(HRMonitoringInterval_1Hour);
  activity_prefs_set_spo2_measurement_interval(HRMonitoringInterval_1Hour);
  pbl_test_assert_eq(activity_prefs_get_spo2_measurement_interval(), HRMonitoringInterval_1Hour);
  const ActivitySpO2Settings bad_spo2 = {.measurement_interval = 200};
  prv_from_phone("spo2Preferences", &bad_spo2, sizeof(bad_spo2));
  pbl_test_assert_eq(activity_prefs_get_spo2_measurement_interval(), HRMonitoringInterval_10Min);
}

// Timeline
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, timeline_peek) {
  timeline_peek_prefs_set_enabled(false);
  pbl_test_assert(!timeline_peek_prefs_get_enabled());
  // applied from Main
  pbl_test_assert_eq(timeline_peek_set_enabled_fake.call_count, 0);
  pbl_test_assert_eq(main_work_call_fake.call_count, 1);
  main_work_call_fake.arg0_val(main_work_call_fake.arg1_val);
  pbl_test_assert_eq(timeline_peek_set_enabled_fake.arg0_val, false);

  timeline_peek_prefs_set_before_time(12);
  pbl_test_assert_eq(timeline_peek_prefs_get_before_time(), 12);
  pbl_test_assert_eq(timeline_peek_set_show_before_time_fake.arg0_val, 12 * 60);

  timeline_peek_prefs_set_unsupported_face_mode(TimelinePeekUnsupportedFaceMode_ShiftUp);
  pbl_test_assert_eq(timeline_peek_prefs_get_unsupported_face_mode(),
                     TimelinePeekUnsupportedFaceMode_ShiftUp);
  const uint8_t bad = TimelinePeekUnsupportedFaceModeCount;
  prv_from_phone("timelineQuickViewWatchfaceFit", &bad, 1);
  pbl_test_assert_eq(timeline_peek_prefs_get_unsupported_face_mode(),
                     TimelinePeekUnsupportedFaceMode_None);
}

// Backing store
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, backing_store_api) {
  pbl_test_assert_eq(prefs_private_get_backing_len((const uint8_t *)"lightTimeoutMs", 14), 4);
  pbl_test_assert_eq(prefs_private_get_backing_len((const uint8_t *)"nope", 4), 0);
  uint32_t value = 5;
  pbl_test_assert(!prefs_private_write_backing((const uint8_t *)"nope", 4, &value, 4));
  pbl_test_assert(!prefs_private_read_backing((const uint8_t *)"nope", 4, &value, 4));
  pbl_test_assert(!prefs_private_write_backing((const uint8_t *)"lightTimeoutMs", 14, &value, 2));
  pbl_test_assert(!prefs_private_read_backing((const uint8_t *)"lightTimeoutMs", 14, &value, 2));

  // events other than inserts, or for unknown keys, are ignored
  s_num_pref_changes = 0;
  PebbleBlobDBEvent event = {.db_id = BlobDBIdPrefs, .type = BlobDBEventTypeDelete};
  event.key = (uint8_t *)"lightTimeoutMs";
  event.key_len = 14;
  prefs_private_handle_blob_db_event(&event);
  event.type = BlobDBEventTypeInsert;
  event.key = (uint8_t *)"nope";
  event.key_len = 4;
  prefs_private_handle_blob_db_event(&event);
  pbl_test_assert_eq(s_num_pref_changes, 0);

  prefs_private_lock();
  prefs_private_unlock();
}

// Loading and migrations
///////////////////////////////////////////////////////////

PBL_TEST(shell_prefs, init_loads_stored_values) {
  const uint32_t timeout = 7777;
  prv_store("lightTimeoutMs", &timeout, sizeof(timeout));
  const uint8_t units = UnitsDistance_KM;
  prv_store("unitsDistance", &units, 1);
  // wrong length: ignored
  const uint16_t wrong = 1;
  prv_store("motionSensitivity", &wrong, sizeof(wrong));
  const uint8_t bad_intensity = 0;
  prv_store("lightIntensity", &bad_intensity, 1);
  const uint8_t bad_preset = 50;
  prv_store("lightPreset", &bad_preset, 1);
  const bool touch = false;
  prv_store("touchEnabled", &touch, 1);

  shell_prefs_set_motion_sensitivity(33);
  shell_prefs_init();
  pbl_test_assert_eq(backlight_get_timeout_ms(), 7777);
  pbl_test_assert_eq(shell_prefs_get_units_distance(), UnitsDistance_KM);
  pbl_test_assert_eq(shell_prefs_get_motion_sensitivity(), 33);
  pbl_test_assert_eq(backlight_get_intensity(), 25);
  pbl_test_assert_eq(backlight_get_preset(), BacklightPreset_Advanced);
  pbl_test_assert(!touch_is_globally_enabled());

  // the services are set up with the loaded values
  pbl_test_assert_eq(prefs_sync_init_fake.call_count, 1);
  pbl_test_assert_eq(accel_manager_update_sensitivity_fake.arg0_val, 33);
  pbl_test_assert_eq(touch_service_set_globally_enabled_fake.arg0_val, false);
  pbl_test_assert_eq(touch_nav_set_enabled_fake.arg0_val, false);
  pbl_test_assert(light_handle_color_prefs_changed_fake.call_count > 0);
  pbl_test_assert(light_set_dark_threshold_fake.call_count > 0);
}

PBL_TEST(shell_prefs, migrate_backlight_behaviour) {
  static const struct {
    BacklightBehaviour behaviour;
    bool enabled;
    bool ambient;
  } cases[] = {
    {BacklightBehaviour_On, true, false},
    {BacklightBehaviour_Off, false, true},
    {BacklightBehaviour_Auto, true, true},
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_spi_flash_init(0, 0x1000000);
    fake_pfs_mount();
    prv_store("lightBehaviour", &cases[i].behaviour, sizeof(cases[i].behaviour));
    shell_prefs_init();
    pbl_test_assert_eq(backlight_is_enabled(), cases[i].enabled);
    pbl_test_assert_eq(backlight_is_ambient_sensor_enabled(), cases[i].ambient);
    pbl_test_assert_eq(prv_stored_len("lightBehaviour", sizeof("lightBehaviour")), 0);
  }
}

PBL_TEST(shell_prefs, migrate_dynamic_intensity) {
  const bool off = false;
  prv_store("lightDynamicIntensity", &off, 1);
  shell_prefs_init();
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Off);
  pbl_test_assert_eq(prv_stored_len("lightDynamicIntensity", sizeof("lightDynamicIntensity")), 0);

  const bool on = true;
  prv_store("lightDynamicIntensity", &on, 1);
  shell_prefs_init();
  pbl_test_assert_eq(backlight_get_dynamic_mode(), BacklightDynamicMode_Standard);
}

PBL_TEST(shell_prefs, migrate_short_hrm_record) {
  // the first record only had the enabled flag
  const bool disabled = false;
  prv_store("hrmPreferences", &disabled, 1);
  shell_prefs_init();
  pbl_test_assert(!activity_prefs_heart_rate_is_enabled());
  pbl_test_assert_eq(activity_prefs_get_hrm_measurement_interval(), HRMonitoringInterval_10Min);
  pbl_test_assert(!activity_prefs_hrm_activity_tracking_is_enabled());
  pbl_test_assert_eq(prv_stored_len("hrmPreferences", sizeof("hrmPreferences")),
                     sizeof(ActivityHRMSettings));
}

PBL_TEST(shell_prefs, migrate_spo2_record) {
  const uint8_t interval = HRMonitoringInterval_1Hour;
  prv_store("spo2Preferences", &interval, 1);
  const bool enabled = true;
  // phone writes leave the terminator out
  prv_store_raw("bloodOxygenPreferences", strlen("bloodOxygenPreferences"), &enabled, 1);
  prv_store("bloodOxygenActivityPreferences", &enabled, 1);
  shell_prefs_init();
  pbl_test_assert(activity_prefs_spo2_is_enabled());
  pbl_test_assert_eq(activity_prefs_get_spo2_measurement_interval(), HRMonitoringInterval_1Hour);
  ActivitySpO2Settings stored;
  prv_read("spo2Preferences", &stored, sizeof(stored));
  pbl_test_assert(stored.activity_tracking_enabled);
  pbl_test_assert_eq(prv_stored_len("bloodOxygenPreferences", strlen("bloodOxygenPreferences")), 0);
  pbl_test_assert_eq(
      prv_stored_len("bloodOxygenActivityPreferences", sizeof("bloodOxygenActivityPreferences")),
      0);

  // nothing to migrate: nothing written
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  shell_prefs_init();
  pbl_test_assert_eq(prv_stored_len("spo2Preferences", sizeof("spo2Preferences")), 0);
}
