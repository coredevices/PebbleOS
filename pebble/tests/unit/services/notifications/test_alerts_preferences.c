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
#include <pebble/shell/prefs.h>
#include <pebble/shell/prefs_private.h>

#define NOTIF_PREFS_FILE_NAME         "/notifpref"
#define NOTIF_PREFS_FILE_LEN          1024
#define PREF_KEY_NOTIF_TEXT_SIZE      "notifTextSize"
#define PREF_KEY_TEXT_STYLE           "textStyle"
#define PREF_KEY_NOTIF_WINDOW_TIMEOUT "notifWindowTimeout"
#define PREF_KEY_DND_AUTO_DISMISS     "dndAutoDismiss"

static const char *s_published_key;
static int s_dnd_updates;

void pbl_wire_publish(struct pbl_wire_channel *channel, void *data) {
  if (channel == &prefs_chan) {
    s_published_key = data;
  }
}

void do_not_disturb_handle_pref_synced(void) {
  ++s_dnd_updates;
}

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
  s_published_key = nullptr;
  s_dnd_updates = 0;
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

PBL_TEST(alerts_preferences, restore_prefers_canonical_key_over_legacy) {
  const uint32_t legacy = 45000;
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_NOTIF_WINDOW_TIMEOUT,
          sizeof(PREF_KEY_NOTIF_WINDOW_TIMEOUT), &legacy, sizeof(legacy));
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(), legacy);

  prv_set_notification_window_timeout(30000);
  alerts_preferences_init();
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(), 30000);
}

PBL_TEST(alerts_preferences, sync_uses_exact_key_and_preserves_value_on_error) {
  uint8_t key[] = PREF_KEY_NOTIF_WINDOW_TIMEOUT;
  PebbleBlobDBEvent event = {
    .type = BlobDBEventTypeInsert,
    .key = key,
    .key_len = sizeof(key),
  };
  const uint32_t legacy = 45000;
  prv_set_notification_window_timeout(30000);
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, (const char *)key, sizeof(key), &legacy,
          sizeof(legacy));
  alerts_preferences_handle_blob_db_event(&event);
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(), legacy);
  pbl_test_assert_str_eq(s_published_key, PREF_KEY_NOTIF_WINDOW_TIMEOUT);
  pbl_test_assert_eq(s_dnd_updates, 0);

  event.key_len--;
  alerts_preferences_handle_blob_db_event(&event);
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(), 30000);
  s_published_key = nullptr;
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, (const char *)key, event.key_len, &legacy,
          1);
  alerts_preferences_handle_blob_db_event(&event);
  pbl_test_assert_eq(alerts_preferences_get_notification_window_timeout_ms(), 30000);
  pbl_test_assert(!s_published_key);
}

PBL_TEST(alerts_preferences, synced_dnd_state_notifies_scheduler) {
  uint8_t key[] = "dndManuallyEnabled";
  const bool enabled = true;
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, (const char *)key, sizeof(key) - 1, &enabled,
          sizeof(enabled));
  PebbleBlobDBEvent event = {
    .type = BlobDBEventTypeInsert,
    .key = key,
    .key_len = sizeof(key) - 1,
  };
  alerts_preferences_handle_blob_db_event(&event);
  pbl_test_assert(alerts_preferences_dnd_is_manually_enabled());
  pbl_test_assert_eq(s_dnd_updates, 1);
  pbl_test_assert_str_eq(s_published_key, "dndManuallyEnabled");
}

static bool prv_dnd_auto_dismiss_stored(bool *value) {
  struct pbl_settings_file file = {};
  pbl_test_assert_eq(pbl_settings_open(&file, NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN), 0);
  const bool found =
      pbl_settings_get(&file, PREF_KEY_DND_AUTO_DISMISS, strlen(PREF_KEY_DND_AUTO_DISMISS), value,
                       sizeof(*value)) == 0;
  pbl_settings_close(&file);
  return found;
}

PBL_TEST(alerts_preferences, dnd_auto_dismiss_defaults_on) {
  alerts_preferences_init();
  pbl_test_assert(alerts_preferences_dnd_get_auto_dismiss());
  bool stored = false;
  pbl_test_assert(prv_dnd_auto_dismiss_stored(&stored));
  pbl_test_assert(stored);
}

PBL_TEST(alerts_preferences, dnd_auto_dismiss_keeps_explicit_off) {
  const bool off = false;
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_DND_AUTO_DISMISS,
          strlen(PREF_KEY_DND_AUTO_DISMISS), &off, sizeof(off));
  alerts_preferences_init();
  pbl_test_assert(!alerts_preferences_dnd_get_auto_dismiss());

  // Legacy phone-pushed records carry the NUL terminator in the key.
  alerts_preferences_dnd_set_auto_dismiss(true);
  pbl_fs_format("/");
  prv_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, PREF_KEY_DND_AUTO_DISMISS,
          sizeof(PREF_KEY_DND_AUTO_DISMISS), &off, sizeof(off));
  alerts_preferences_init();
  pbl_test_assert(!alerts_preferences_dnd_get_auto_dismiss());
  bool stored = true;
  pbl_test_assert(!prv_dnd_auto_dismiss_stored(&stored));
}
