/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>
#include <pbl/util/units.h>

#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/shell/prefs_private.h>

#define NOTIF_PREFS_FILE_NAME         "/notifpref"
#define NOTIF_PREFS_FILE_LEN          1024
#define PREF_KEY_NOTIF_TEXT_SIZE      "notifTextSize"
#define PREF_KEY_TEXT_STYLE           "textStyle"
#define PREF_KEY_NOTIF_WINDOW_TIMEOUT "notifWindowTimeout"

static void prv_set(const char *file_name, int file_len, const char *key, size_t key_len,
                    const void *val, size_t val_len) {
  struct pbl_settings_file file = {};
  pbl_test_assert_eq(pbl_settings_open(&file, file_name, file_len), 0);
  pbl_test_assert_eq(pbl_settings_set(&file, key, key_len, val, val_len), 0);
  pbl_settings_close(&file);
}

// Shell pref keys are stored with their NUL terminator, notification pref keys without.
static void prv_set_system_text_style(uint8_t style) {
  prv_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, PREF_KEY_TEXT_STYLE,
          sizeof(PREF_KEY_TEXT_STYLE), &style, sizeof(style));
}

static void prv_set_notification_text_size(PreferredContentSize size) {
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_NOTIF_TEXT_SIZE,
          strlen(PREF_KEY_NOTIF_TEXT_SIZE), &size, sizeof(size));
}

static bool prv_notification_text_size_stored(void) {
  struct pbl_settings_file file = {};
  pbl_test_assert_eq(pbl_settings_open(&file, NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN), 0);
  const bool exists =
      pbl_settings_exists(&file, PREF_KEY_NOTIF_TEXT_SIZE, strlen(PREF_KEY_NOTIF_TEXT_SIZE));
  pbl_settings_close(&file);
  return exists;
}

PBL_TEST_SETUP(alerts_preferences) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
}

PBL_TEST_TEARDOWN(alerts_preferences) {
}

PBL_TEST(alerts_preferences, text_size_defaults_to_system) {
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(),
                     NotificationContentSizeSystem);
  pbl_test_assert(prv_notification_text_size_stored());
}

PBL_TEST(alerts_preferences, text_size_stored_default_follows_system_once) {
  prv_set_notification_text_size(PreferredContentSizeDefault);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(),
                     NotificationContentSizeSystem);

  // Choosing Default again afterwards sticks.
  alerts_preferences_set_notification_content_size(PreferredContentSizeDefault);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(),
                     PreferredContentSizeDefault);
}

PBL_TEST(alerts_preferences, text_size_migrates_from_system) {
  prv_set_system_text_style(PreferredContentSizeSmall);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(), PreferredContentSizeSmall);
  pbl_test_assert(prv_notification_text_size_stored());

  // The migrated value sticks even when the system Text Size changes afterwards.
  prv_set_system_text_style(PreferredContentSizeLarge);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(), PreferredContentSizeSmall);
}

PBL_TEST(alerts_preferences, text_size_keeps_existing_pref) {
  prv_set_system_text_style(PreferredContentSizeSmall);
  prv_set_notification_text_size(PreferredContentSizeExtraLarge);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(),
                     PreferredContentSizeExtraLarge);
}

static PreferredContentSize s_system_content_size;

PreferredContentSize system_theme_get_content_size(void) {
  return s_system_content_size;
}

PBL_TEST(alerts_preferences, menu_text_size_is_larger_of_notification_and_system) {
  alerts_preferences_init();
  s_system_content_size = PreferredContentSizeLarge;

  alerts_preferences_set_notification_content_size(PreferredContentSizeMedium);
  pbl_test_assert_eq(alerts_preferences_get_notification_menu_content_size(),
                     PreferredContentSizeLarge);

  alerts_preferences_set_notification_content_size(PreferredContentSizeExtraLarge);
  pbl_test_assert_eq(alerts_preferences_get_notification_menu_content_size(),
                     PreferredContentSizeExtraLarge);

  alerts_preferences_set_notification_content_size(NotificationContentSizeSystem);
  pbl_test_assert_eq(alerts_preferences_get_notification_menu_content_size(),
                     NotificationContentSizeSystem);
}

PBL_TEST(alerts_preferences, text_size_ignores_invalid_system_value) {
  prv_set_system_text_style(0xff);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_content_size(),
                     NotificationContentSizeSystem);
}

static void prv_set_notification_window_timeout(uint32_t timeout_ms) {
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_NOTIF_WINDOW_TIMEOUT,
          strlen(PREF_KEY_NOTIF_WINDOW_TIMEOUT), &timeout_ms, sizeof(timeout_ms));
}

PBL_TEST(alerts_preferences, window_timeout_below_minimum) {
  prv_set_notification_window_timeout(0);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(),
                     NOTIF_WINDOW_TIMEOUT_MIN);
}

PBL_TEST(alerts_preferences, window_timeout_keeps_valid_values) {
  prv_set_notification_window_timeout(30 * PBL_MSEC_PER_SEC);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(),
                     30 * PBL_MSEC_PER_SEC);

  prv_set_notification_window_timeout(NOTIF_WINDOW_TIMEOUT_INFINITE);
  alerts_preferences_init();
  pbl_test_assert(alerts_preferences_get_notification_window_timeout_ms() ==
                  NOTIF_WINDOW_TIMEOUT_INFINITE);
}
