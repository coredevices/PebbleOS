/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>
#include <pbl/util/units.h>

#include <clar.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <shell/prefs_private.h>

#define NOTIF_PREFS_FILE_NAME         "/notifpref"
#define NOTIF_PREFS_FILE_LEN          1024
#define PREF_KEY_NOTIF_TEXT_SIZE      "notifTextSize"
#define PREF_KEY_TEXT_STYLE           "textStyle"
#define PREF_KEY_NOTIF_WINDOW_TIMEOUT "notifWindowTimeout"

static void prv_set(const char *file_name, int file_len, const char *key, size_t key_len,
                    const void *val, size_t val_len) {
  struct pbl_settings_file file = {};
  cl_assert_equal_i(pbl_settings_open(&file, file_name, file_len), 0);
  cl_assert_equal_i(pbl_settings_set(&file, key, key_len, val, val_len), 0);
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
  cl_assert_equal_i(pbl_settings_open(&file, NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN), 0);
  const bool exists =
      pbl_settings_exists(&file, PREF_KEY_NOTIF_TEXT_SIZE, strlen(PREF_KEY_NOTIF_TEXT_SIZE));
  pbl_settings_close(&file);
  return exists;
}

void test_alerts_preferences__initialize(void) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
}

void test_alerts_preferences__cleanup(void) {
}

void test_alerts_preferences__text_size_defaults_to_platform(void) {
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_content_size(),
                    PreferredContentSizeDefault);
  cl_assert(prv_notification_text_size_stored());
}

void test_alerts_preferences__text_size_migrates_from_system(void) {
  prv_set_system_text_style(PreferredContentSizeSmall);
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_content_size(), PreferredContentSizeSmall);
  cl_assert(prv_notification_text_size_stored());

  // The migrated value sticks even when the system Text Size changes afterwards.
  prv_set_system_text_style(PreferredContentSizeLarge);
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_content_size(), PreferredContentSizeSmall);
}

void test_alerts_preferences__text_size_keeps_existing_pref(void) {
  prv_set_system_text_style(PreferredContentSizeSmall);
  prv_set_notification_text_size(NotificationContentSizeSystem);
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_content_size(),
                    NotificationContentSizeSystem);
}

void test_alerts_preferences__text_size_ignores_invalid_system_value(void) {
  prv_set_system_text_style(0xff);
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_content_size(),
                    PreferredContentSizeDefault);
}

static void prv_set_notification_window_timeout(uint32_t timeout_ms) {
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_NOTIF_WINDOW_TIMEOUT,
          strlen(PREF_KEY_NOTIF_WINDOW_TIMEOUT), &timeout_ms, sizeof(timeout_ms));
}

void test_alerts_preferences__window_timeout_below_minimum(void) {
  prv_set_notification_window_timeout(0);
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_window_timeout_ms(),
                    NOTIF_WINDOW_TIMEOUT_MIN);
}

void test_alerts_preferences__window_timeout_keeps_valid_values(void) {
  prv_set_notification_window_timeout(30 * PBL_MSEC_PER_SEC);
  alerts_preferences_init();
  cl_assert_equal_i(alerts_preferences_get_notification_window_timeout_ms(), 30 * PBL_MSEC_PER_SEC);

  prv_set_notification_window_timeout(NOTIF_WINDOW_TIMEOUT_INFINITE);
  alerts_preferences_init();
  cl_assert(alerts_preferences_get_notification_window_timeout_ms() ==
            NOTIF_WINDOW_TIMEOUT_INFINITE);
}

#define PREF_KEY_DND_AUTO_DISMISS "dndAutoDismiss"

static bool prv_dnd_auto_dismiss_stored(bool *value) {
  struct pbl_settings_file file = {};
  cl_assert_equal_i(pbl_settings_open(&file, NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN), 0);
  const bool found = pbl_settings_get(&file, PREF_KEY_DND_AUTO_DISMISS,
                                      strlen(PREF_KEY_DND_AUTO_DISMISS), value, sizeof(*value)) == 0;
  pbl_settings_close(&file);
  return found;
}

void test_alerts_preferences__dnd_auto_dismiss_defaults_on(void) {
  alerts_preferences_init();
  cl_assert(alerts_preferences_dnd_get_auto_dismiss());
  bool stored = false;
  cl_assert(prv_dnd_auto_dismiss_stored(&stored));
  cl_assert(stored);
}

void test_alerts_preferences__dnd_auto_dismiss_keeps_explicit_off(void) {
  const bool off = false;
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_DND_AUTO_DISMISS,
          strlen(PREF_KEY_DND_AUTO_DISMISS), &off, sizeof(off));
  alerts_preferences_init();
  cl_assert(!alerts_preferences_dnd_get_auto_dismiss());

  // Legacy phone-pushed records carry the NUL terminator in the key.
  alerts_preferences_dnd_set_auto_dismiss(true);
  pbl_fs_format("/");
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_DND_AUTO_DISMISS,
          sizeof(PREF_KEY_DND_AUTO_DISMISS), &off, sizeof(off));
  alerts_preferences_init();
  cl_assert(!alerts_preferences_dnd_get_auto_dismiss());
  bool stored = true;
  cl_assert(!prv_dnd_auto_dismiss_stored(&stored));
}
