/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/watch_app_prefs_db.h>
#include <pebble/services/weather/weather_service_private.h>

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

extern const char *PREF_KEY_SEND_TEXT_APP;
#define SEND_TEXT_KEY     ((uint8_t *)PREF_KEY_SEND_TEXT_APP)
#define SEND_TEXT_KEY_LEN (strlen(PREF_KEY_SEND_TEXT_APP))

#define INVALID_KEY     ((uint8_t *)"thisIsNotAnApp")
#define INVALID_KEY_LEN strlen((char *)INVALID_KEY)

#define NUM_SEND_TEXT_CONTACTS (5)
#define SEND_TEXT_DATA_LEN \
  (sizeof(SerializedSendTextPrefs) + (sizeof(SerializedSendTextContact) * NUM_SEND_TEXT_CONTACTS))
static uint8_t s_send_text_prefs[SEND_TEXT_DATA_LEN];

#define WEATHER_KEY           ((uint8_t *)PREF_KEY_WEATHER_APP)
#define WEATHER_KEY_LEN       (strlen(PREF_KEY_WEATHER_APP))
#define NUM_WEATHER_LOCATIONS (4)
#define WEATHER_DATA_SIZE \
  (sizeof(SerializedWeatherAppPrefs) + (sizeof(Uuid) * NUM_WEATHER_LOCATIONS))
static uint8_t s_weather_prefs[WEATHER_DATA_SIZE];

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(watch_app_prefs_db) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  watch_app_prefs_db_init();

  // Set up our test prefs with some random data
  SerializedSendTextPrefs *prefs = (SerializedSendTextPrefs *)s_send_text_prefs;
  prefs->num_contacts = NUM_SEND_TEXT_CONTACTS;
  for (int i = 0; i < NUM_SEND_TEXT_CONTACTS; ++i) {
    prefs->contacts[i] = (SerializedSendTextContact){
      .is_fav = (i < (NUM_SEND_TEXT_CONTACTS / 2)),
    };
    uuid_generate(&prefs->contacts[i].contact_uuid);
    uuid_generate(&prefs->contacts[i].address_uuid);
  }

  SerializedWeatherAppPrefs *weather_prefs = (SerializedWeatherAppPrefs *)s_weather_prefs;
  weather_prefs->num_locations = NUM_WEATHER_LOCATIONS;
  for (int i = 0; i < NUM_WEATHER_LOCATIONS; i++) {
    uuid_generate(&weather_prefs->locations[i]);
  }
}

PBL_TEST_TEARDOWN(watch_app_prefs_db) {
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(watch_app_prefs_db, insert_send_text) {
  const int data_len = sizeof(s_send_text_prefs);

  pbl_test_assert_eq(
      watch_app_prefs_db_insert(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, s_send_text_prefs, data_len), 0);
  pbl_test_assert_eq(watch_app_prefs_db_get_len(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN), data_len);

  // Make sure we get back the correct data
  uint8_t send_text_prefs_out[data_len];
  pbl_test_assert_eq(
      watch_app_prefs_db_read(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, send_text_prefs_out, data_len), 0);
  pbl_test_assert_mem_eq(s_send_text_prefs, send_text_prefs_out, data_len);

  // Make sure we reject malformed data (not aligned to list size)
  pbl_test_assert_eq(watch_app_prefs_db_insert(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, s_send_text_prefs,
                                               (data_len + 1)),
                     -EINVAL);

  // Make sure we reject data that is too small to hold all entries
  pbl_test_assert_eq(watch_app_prefs_db_insert(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, s_send_text_prefs,
                                               (data_len - sizeof(SerializedSendTextContact))),
                     -EINVAL);

  // Make sure we reject keys we don't recognize
  pbl_test_assert_eq(
      watch_app_prefs_db_insert(INVALID_KEY, INVALID_KEY_LEN, s_send_text_prefs, data_len),
      -EINVAL);
}

PBL_TEST(watch_app_prefs_db, insert_weather) {
  const int data_len = sizeof(s_weather_prefs);

  pbl_test_assert_eq(
      watch_app_prefs_db_insert(WEATHER_KEY, WEATHER_KEY_LEN, s_weather_prefs, data_len), 0);
  pbl_test_assert_eq(watch_app_prefs_db_get_len(WEATHER_KEY, WEATHER_KEY_LEN), data_len);

  // Make sure we get back the correct data
  uint8_t weather_prefs_out[data_len];
  pbl_test_assert_eq(
      watch_app_prefs_db_read(WEATHER_KEY, WEATHER_KEY_LEN, weather_prefs_out, data_len), 0);
  pbl_test_assert_mem_eq(s_weather_prefs, weather_prefs_out, data_len);

  // Make sure we reject malformed data (not aligned to list size)
  pbl_test_assert_eq(
      watch_app_prefs_db_insert(WEATHER_KEY, WEATHER_KEY_LEN, s_weather_prefs, (data_len + 1)),
      -EINVAL);

  // Make sure we reject data that is too small to hold all entries
  pbl_test_assert_eq(watch_app_prefs_db_insert(WEATHER_KEY, WEATHER_KEY_LEN, s_weather_prefs,
                                               (data_len - sizeof(SerializedWeatherAppPrefs))),
                     -EINVAL);
}

PBL_TEST(watch_app_prefs_db, insert_remove) {
  pbl_test_assert_eq(watch_app_prefs_db_insert(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, s_send_text_prefs,
                                               sizeof(s_send_text_prefs)),
                     0);
  pbl_test_assert_eq(watch_app_prefs_db_delete(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN), 0);
  pbl_test_assert_eq(watch_app_prefs_db_get_len(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN), 0);

  pbl_test_assert_eq(watch_app_prefs_db_insert(WEATHER_KEY, WEATHER_KEY_LEN, s_weather_prefs,
                                               sizeof(s_weather_prefs)),
                     0);
  pbl_test_assert_eq(watch_app_prefs_db_delete(WEATHER_KEY, WEATHER_KEY_LEN), 0);
  pbl_test_assert_eq(watch_app_prefs_db_get_len(WEATHER_KEY, WEATHER_KEY_LEN), 0);
}

PBL_TEST(watch_app_prefs_db, flush) {
  pbl_test_assert_eq(watch_app_prefs_db_insert(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, s_send_text_prefs,
                                               sizeof(s_send_text_prefs)),
                     0);
  pbl_test_assert_eq(watch_app_prefs_db_insert(WEATHER_KEY, WEATHER_KEY_LEN, s_weather_prefs,
                                               sizeof(s_weather_prefs)),
                     0);
  pbl_test_assert_eq(watch_app_prefs_db_flush(), 0);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(watch_app_prefs_db_get_len(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN), 0);
}

PBL_TEST(watch_app_prefs_db, get_send_text) {
  const int data_len = sizeof(s_send_text_prefs);

  pbl_test_assert_eq(
      watch_app_prefs_db_insert(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN, s_send_text_prefs, data_len), 0);
  pbl_test_assert_eq(watch_app_prefs_db_get_len(SEND_TEXT_KEY, SEND_TEXT_KEY_LEN), data_len);

  SerializedSendTextPrefs *send_text_prefs_out = watch_app_prefs_get_send_text();
  pbl_test_assert_mem_eq(s_send_text_prefs, send_text_prefs_out, data_len);
  pbl_free(send_text_prefs_out);
}

PBL_TEST(watch_app_prefs_db, get_weather) {
  const int data_len = sizeof(s_weather_prefs);

  pbl_test_assert_eq(
      watch_app_prefs_db_insert(WEATHER_KEY, WEATHER_KEY_LEN, s_weather_prefs, data_len), 0);
  pbl_test_assert_eq(watch_app_prefs_db_get_len(WEATHER_KEY, WEATHER_KEY_LEN), data_len);

  SerializedWeatherAppPrefs *weather_prefs_out = watch_app_prefs_get_weather();
  pbl_test_assert_mem_eq(s_weather_prefs, weather_prefs_out, data_len);
  watch_app_prefs_destroy_weather(weather_prefs_out);
}
