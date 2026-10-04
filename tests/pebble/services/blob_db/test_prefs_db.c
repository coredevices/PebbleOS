/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <clar.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/blob_db/prefs_db.h>
#include <shell/prefs.h>
#include <shell/prefs_private.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_kernel_services_notifications.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <stubs_dark_mode_updater.h>

extern void shell_prefs_init(void);

void prefs_sync_init(void) {
}

void event_put(PebbleEvent *event) {
}

void language_pack_enable(bool enable) {
}

void test_prefs_db__initialize(void) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
}

void test_prefs_db__cleanup(void) {
}

void test_prefs_db__get_length(void) {
  Uuid uuid = {0, 1, 2, 3};
  const char *key = "workerId";
  int key_len = strlen(key);
  cl_assert_equal_i(prefs_db_insert((uint8_t *)key, key_len, (uint8_t *)&uuid, sizeof(uuid)), 0);
  cl_assert_equal_i(prefs_db_get_len((uint8_t *)key, key_len), sizeof(uuid));
}

void test_prefs_db__insert_and_read(void) {
  uint32_t set_value = 42;

  // NOTE: We intentionally put one garbage character after the key to catch errors
  // that assume the key is 0 terminated
  const char *key = "lightTimeoutMsX";
  int key_len = strlen(key) - 1;

  // Set initial value
  backlight_set_timeout_ms(set_value + 1);

  // Insert and check the length
  cl_assert_equal_i(
      prefs_db_insert((uint8_t *)key, key_len, (uint8_t *)&set_value, sizeof(set_value)), 0);
  cl_assert_equal_i(prefs_db_get_len((uint8_t *)key, key_len), sizeof(set_value));

  // Read it back
  uint32_t get_value;
  cl_assert_equal_i(
      prefs_db_read((uint8_t *)key, key_len, (uint8_t *)&get_value, sizeof(get_value)), 0);
  cl_assert_equal_i(set_value, get_value);

  // If we get the pref setting now, it should still be the old value because we haven't
  // issued the blob_db update event yet
  uint32_t get_pref = backlight_get_timeout_ms();
  cl_assert_equal_i(get_pref, set_value + 1);

  // Issue the blob_db update event
  PebbleBlobDBEvent event = (PebbleBlobDBEvent){
    .db_id = BlobDBIdPrefs,
    .type = BlobDBEventTypeInsert,
    .key = (uint8_t *)key,
    .key_len = key_len,
  };
  prefs_private_handle_blob_db_event(&event);
  get_pref = backlight_get_timeout_ms();
  cl_assert(get_pref == get_value);

  // Set new value using the set call and read it back using prefs_db
  uint32_t new_set_value = 4242;
  backlight_set_timeout_ms(new_set_value);
  cl_assert_equal_i(
      prefs_db_read((uint8_t *)key, key_len, (uint8_t *)&get_value, sizeof(get_value)), 0);
  cl_assert_equal_i(new_set_value, get_value);

  // Try and insert an unknown key. It should fail
  const char *bad_key = "bad_key";
  int bad_key_len = strlen(bad_key);
  cl_assert(prefs_db_insert((uint8_t *)bad_key, bad_key_len, (uint8_t *)&set_value,
                            sizeof(set_value)) < 0);
  cl_assert(prefs_db_get_len((uint8_t *)bad_key, bad_key_len) < 0);
  cl_assert(
      prefs_db_read((uint8_t *)bad_key, bad_key_len, (uint8_t *)&get_value, sizeof(get_value)) < 0);

  // Try and insert the wrong size for a known key, it should fail
  cl_assert(prefs_db_insert((uint8_t *)key, key_len, (uint8_t *)&set_value, sizeof(set_value) + 1) <
            0);
  // Read it back
  cl_assert(prefs_db_read((uint8_t *)key, key_len, (uint8_t *)&get_value, sizeof(get_value) + 1) <
            0);
}

static void prv_insert_from_phone(const char *key, const void *value, size_t value_len) {
  const int key_len = strlen(key);
  cl_assert_equal_i(prefs_db_insert((uint8_t *)key, key_len, (uint8_t *)value, value_len), 0);
  PebbleBlobDBEvent event = (PebbleBlobDBEvent){
    .db_id = BlobDBIdPrefs,
    .type = BlobDBEventTypeInsert,
    .key = (uint8_t *)key,
    .key_len = key_len,
  };
  prefs_private_handle_blob_db_event(&event);
}

void test_prefs_db__dark_mode(void) {
  shell_prefs_set_dark_mode(DarkModeScheduled);
  cl_assert_equal_i(shell_prefs_get_dark_mode(), DarkModeScheduled);

  const uint8_t on = DarkModeOn;
  prv_insert_from_phone("darkMode", &on, sizeof(on));
  cl_assert_equal_i(shell_prefs_get_dark_mode(), DarkModeOn);

  // An out of range mode falls back to Off, also in the backing store
  const uint8_t invalid = DarkModeCount;
  prv_insert_from_phone("darkMode", &invalid, sizeof(invalid));
  cl_assert_equal_i(shell_prefs_get_dark_mode(), DarkModeOff);
  uint8_t stored;
  cl_assert_equal_i(prefs_db_read((uint8_t *)"darkMode", strlen("darkMode"), &stored, 1), 0);
  cl_assert_equal_i(stored, DarkModeOff);
}

void test_prefs_db__dark_mode_schedule(void) {
  const DarkModeSchedule schedule = {
    .from_hour = 22,
    .from_minute = 30,
    .to_hour = 6,
    .to_minute = 15,
  };
  shell_prefs_set_dark_mode_schedule(&schedule);
  DarkModeSchedule read;
  shell_prefs_get_dark_mode_schedule(&read);
  cl_assert_equal_m(&read, &schedule, sizeof(schedule));

  // Any out of range field resets the whole schedule to the default
  const DarkModeSchedule invalid[] = {
    {.from_hour = 24},
    {.from_minute = 60},
    {.to_hour = 24},
    {.to_minute = 60},
  };
  const DarkModeSchedule expected = {.from_hour = 19, .from_minute = 0, .to_hour = 7};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(invalid); i++) {
    shell_prefs_set_dark_mode_schedule(&schedule);
    prv_insert_from_phone("darkModeSchedule", &invalid[i], sizeof(invalid[i]));
    shell_prefs_get_dark_mode_schedule(&read);
    cl_assert_equal_m(&read, &expected, sizeof(expected));
  }
}

void test_prefs_db__backlight_preset_from_phone(void) {
  backlight_set_preset(BacklightPreset_Advanced);
  backlight_set_intensity(10);
  backlight_set_timeout_ms(3000);

  const uint8_t max = BacklightPreset_MaxBrightness;
  prv_insert_from_phone("lightPreset", &max, sizeof(max));
  fake_sys_work_callbacks_invoke_pending();
  cl_assert_equal_i(backlight_get_intensity(), 100);
  cl_assert_equal_i(backlight_get_timeout_ms(), 5000);
  cl_assert_equal_i(backlight_get_preset(), BacklightPreset_MaxBrightness);

  // Advanced leaves the underlying settings alone
  backlight_set_intensity(10);
  const uint8_t advanced = BacklightPreset_Advanced;
  prv_insert_from_phone("lightPreset", &advanced, sizeof(advanced));
  fake_sys_work_callbacks_invoke_pending();
  cl_assert_equal_i(backlight_get_intensity(), 10);
  cl_assert_equal_i(backlight_get_preset(), BacklightPreset_Advanced);
}

void test_prefs_db__insights_style_from_phone(void) {
  cl_assert_equal_i(activity_prefs_get_insights_style(), ActivityInsightsStyle_Standard);

  const uint8_t playful = ActivityInsightsStyle_Playful;
  prv_insert_from_phone("activityInsightsStyle", &playful, sizeof(playful));
  cl_assert_equal_i(activity_prefs_get_insights_style(), ActivityInsightsStyle_Playful);

  // A style from a newer phone app reads as the standard one
  const uint8_t unknown = ActivityInsightsStyleCount + 1;
  prv_insert_from_phone("activityInsightsStyle", &unknown, sizeof(unknown));
  cl_assert_equal_i(activity_prefs_get_insights_style(), ActivityInsightsStyle_Standard);
}

void test_prefs_db__activity_summary_minute_from_phone(void) {
  cl_assert_equal_i(activity_prefs_get_activity_summary_minute(), ACTIVITY_DEFAULT_SUMMARY_MINUTE);

  const uint16_t valid_minutes[] = {
    (22 * PBL_MIN_PER_HOUR) + 30,
    0,
    PBL_MIN_PER_DAY - 1,
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(valid_minutes); i++) {
    prv_insert_from_phone("activitySummaryMinute", &valid_minutes[i], sizeof(valid_minutes[i]));
    cl_assert_equal_i(activity_prefs_get_activity_summary_minute(), valid_minutes[i]);
  }

  // Out-of-range values fall back to the default, also in the backing store
  const uint16_t invalid_minutes[] = {
    PBL_MIN_PER_DAY,
    UINT16_MAX,
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(invalid_minutes); i++) {
    const uint16_t custom = 21 * PBL_MIN_PER_HOUR;
    prv_insert_from_phone("activitySummaryMinute", &custom, sizeof(custom));
    prv_insert_from_phone("activitySummaryMinute", &invalid_minutes[i], sizeof(invalid_minutes[i]));
    cl_assert_equal_i(activity_prefs_get_activity_summary_minute(),
                      ACTIVITY_DEFAULT_SUMMARY_MINUTE);

    uint16_t stored = 0;
    cl_assert_equal_i(
        prefs_db_read((uint8_t *)"activitySummaryMinute", strlen("activitySummaryMinute"),
                      (uint8_t *)&stored, sizeof(stored)),
        0);
    cl_assert_equal_i(stored, ACTIVITY_DEFAULT_SUMMARY_MINUTE);
  }

  // Direct setter updates the pref and ignores out-of-range values
  activity_prefs_set_activity_summary_minute(23 * PBL_MIN_PER_HOUR);
  cl_assert_equal_i(activity_prefs_get_activity_summary_minute(), 23 * PBL_MIN_PER_HOUR);
  activity_prefs_set_activity_summary_minute(PBL_MIN_PER_DAY);
  cl_assert_equal_i(activity_prefs_get_activity_summary_minute(), 23 * PBL_MIN_PER_HOUR);

  // Wrong value length is rejected
  const uint8_t wrong_len = 0;
  cl_assert(prefs_db_insert((uint8_t *)"activitySummaryMinute", strlen("activitySummaryMinute"),
                            &wrong_len, sizeof(wrong_len)) < 0);
}

// Button lock
////////////////////////////////////////////////////////////////

static uint32_t prv_read_u32(const char *key) {
  uint32_t value;
  cl_assert_equal_i(prefs_db_read((uint8_t *)key, strlen(key), (uint8_t *)&value, sizeof(value)),
                    0);
  return value;
}

void test_prefs_db__button_lock_hold_rejects_invalid_values(void) {
  uint32_t hold_ms = 3000;
  prv_insert_from_phone("buttonLockHoldMs", &hold_ms, sizeof(hold_ms));
  cl_assert_equal_i(shell_prefs_get_button_lock_hold_ms(), 3000);

  // 0 used to mean off, 10 s runs into the PMIC back-button reset.
  const uint32_t invalid[] = {0, 10000, 7};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(invalid); i++) {
    hold_ms = invalid[i];
    prv_insert_from_phone("buttonLockHoldMs", &hold_ms, sizeof(hold_ms));
    cl_assert_equal_i(shell_prefs_get_button_lock_hold_ms(), 2000);
    cl_assert_equal_i(prv_read_u32("buttonLockHoldMs"), 2000);
  }
}

void test_prefs_db__button_lock_auto_rejects_invalid_values(void) {
  uint32_t auto_ms = 30000;
  prv_insert_from_phone("buttonLockAutoMs", &auto_ms, sizeof(auto_ms));
  cl_assert_equal_i(shell_prefs_get_button_lock_auto_ms(), 30000);

  // An unknown duration falls back to off, never to some short timeout.
  auto_ms = 7;
  prv_insert_from_phone("buttonLockAutoMs", &auto_ms, sizeof(auto_ms));
  cl_assert_equal_i(shell_prefs_get_button_lock_auto_ms(), 0);
  cl_assert_equal_i(prv_read_u32("buttonLockAutoMs"), 0);

  ButtonLockAutoScope scope = ButtonLockAutoScopeGeneralUse;
  prv_insert_from_phone("buttonLockAutoScope", &scope, sizeof(scope));
  cl_assert_equal_i(shell_prefs_get_button_lock_auto_scope(), ButtonLockAutoScopeGeneralUse);
  scope = ButtonLockAutoScopeCount;
  prv_insert_from_phone("buttonLockAutoScope", &scope, sizeof(scope));
  cl_assert_equal_i(shell_prefs_get_button_lock_auto_scope(), ButtonLockAutoScopeBoth);
}

void test_prefs_db__button_lock_auto_getters_guard_the_boot_load(void) {
  // The boot load bypasses the handlers, so the getters must not trust the stored values.
  const uint32_t auto_ms = 7;
  const ButtonLockAutoScope scope = ButtonLockAutoScopeCount;
  cl_assert(prefs_private_write_backing((uint8_t *)"buttonLockAutoMs", strlen("buttonLockAutoMs"),
                                        &auto_ms, sizeof(auto_ms)));
  cl_assert(prefs_private_write_backing((uint8_t *)"buttonLockAutoScope",
                                        strlen("buttonLockAutoScope"), &scope, sizeof(scope)));
  shell_prefs_init();
  cl_assert_equal_i(shell_prefs_get_button_lock_auto_ms(), 0);
  cl_assert_equal_i(shell_prefs_get_button_lock_auto_scope(), ButtonLockAutoScopeBoth);
}

void test_prefs_db__button_lock_auto_off_clears_the_pause(void) {
  shell_prefs_set_button_lock_auto_ms(10000);
  shell_prefs_set_button_lock_auto_paused(true);
  shell_prefs_set_button_lock_auto_ms(0);
  cl_assert(!shell_prefs_get_button_lock_auto_paused());
}

void test_prefs_db__button_lock_combo_rejects_invalid_values(void) {
  ButtonLockCombo combo = ButtonLockComboUpSelect;
  prv_insert_from_phone("buttonLockCombo", &combo, sizeof(combo));
  cl_assert_equal_i(shell_prefs_get_button_lock_combo(), ButtonLockComboUpSelect);

  combo = ButtonLockComboCount;
  prv_insert_from_phone("buttonLockCombo", &combo, sizeof(combo));
  cl_assert_equal_i(shell_prefs_get_button_lock_combo(), ButtonLockComboOff);
  cl_assert_equal_i(prv_read_u32("buttonLockCombo"), ButtonLockComboOff);

  // The boot load bypasses the handlers.
  combo = ButtonLockComboCount;
  cl_assert(prefs_private_write_backing((uint8_t *)"buttonLockCombo", strlen("buttonLockCombo"),
                                        &combo, sizeof(combo)));
  shell_prefs_init();
  cl_assert_equal_i(shell_prefs_get_button_lock_combo(), ButtonLockComboOff);
}
