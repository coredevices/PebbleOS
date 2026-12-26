/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "blob_db/weather_data_shared.h"

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/mutex.h>
#include <pbl/pp/protocol.h>
#include <pbl/util/pstring.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/weather_db.h>
#include <pebble/services/weather/weather_service.h>
#include <pebble/services/weather/weather_service_private.h>
#include <pebble/services/weather/weather_types.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pbl_malloc.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>

// Stubs
////////////////////////////////////////////////////////////////

static bool s_location_valid;
static int16_t s_latitude_e2;
static int16_t s_longitude_e2;

void light_set_location(bool valid, int16_t lat_e2, int16_t lon_e2) {
  s_location_valid = valid;
  s_latitude_e2 = lat_e2;
  s_longitude_e2 = lon_e2;
}

static struct pbl_wire_subscriber *s_blob_db_subscriber;
void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  if (subscriber->chan == &blob_db_chan) {
    s_blob_db_subscriber = subscriber;
  }
}

static PebbleBlobDBEvent s_blob_db_change;
bool blob_db_get_change(void *data, struct blob_db_change *change) {
  *change = (struct blob_db_change){
    .event = s_blob_db_change,
  };
  if (s_blob_db_change.key) {
    memcpy(change->key, s_blob_db_change.key, s_blob_db_change.key_len);
    change->event.key = change->key;
  }
  return true;
}

static void prv_blob_db_changed(PebbleBlobDBEvent change) {
  s_blob_db_change = change;
  s_blob_db_subscriber->fn(nullptr, s_blob_db_subscriber->context);
}

void app_session_get_system_capabilities(struct pbl_pp_capabilities *capabilities) {
  capabilities->weather_app_support = 1;
}

// A record written to the DB when `s_write_on_unlock_mutex` is next unlocked, as the phone can
// between two DB calls
static const struct pbl_mutex *s_last_unlocked;
static const struct pbl_mutex *s_write_on_unlock_mutex;
static const WeatherDBKey *s_write_on_unlock_key;
static WeatherDBEntry *s_write_on_unlock_entry;
static size_t s_write_on_unlock_size;

void pbl_mutex_unlock(struct pbl_mutex *m) {
  s_last_unlocked = m;
  if (!s_write_on_unlock_entry || m != s_write_on_unlock_mutex) {
    return;
  }
  WeatherDBEntry *entry = s_write_on_unlock_entry;
  s_write_on_unlock_entry = nullptr;
  pbl_test_assert_eq(0, weather_db_insert((uint8_t *)s_write_on_unlock_key, sizeof(WeatherDBKey),
                                          (uint8_t *)entry, s_write_on_unlock_size));
}

PBL_TEST_SETUP(weather_service) {
  s_write_on_unlock_entry = nullptr;
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  weather_db_init();
  weather_service_init();
  weather_shared_data_init();
}

PBL_TEST_TEARDOWN(weather_service) {
  weather_shared_data_cleanup();
}

static const WeatherLocationForecast s_forecasts[] = {
  {.location_name = TEST_WEATHER_DB_LOCATION_PALO_ALTO,
   .is_current_location = true,
   .current_temp = 68,
   .today_high = 68,
   .today_low = 52,
   .current_weather_type = WeatherType_Sun,
   .current_weather_phrase = TEST_WEATHER_DB_SHORT_PHRASE_SUNNY,
   .tomorrow_high = 70,
   .tomorrow_low = 60,
   .tomorrow_weather_type = WeatherType_CloudyDay},
  {.location_name = TEST_WEATHER_DB_LOCATION_KITCHENER,
   .is_current_location = false,
   .current_temp = -10,
   .today_high = 0,
   .today_low = -11,
   .current_weather_type = WeatherType_PartlyCloudy,
   .current_weather_phrase = TEST_WEATHER_DB_SHORT_PHRASE_PARTLY_CLOUDY,
   .tomorrow_high = 2,
   .tomorrow_low = -3,
   .tomorrow_weather_type = WeatherType_CloudyDay},
  {.location_name = TEST_WEATHER_DB_LOCATION_WATERLOO,
   .is_current_location = false,
   .current_temp = -99,
   .today_high = -98,
   .today_low = -99,
   .current_weather_type = WeatherType_HeavySnow,
   .current_weather_phrase = TEST_WEATHER_DB_SHORT_PHRASE_HEAVY_SNOW,
   .tomorrow_high = 2,
   .tomorrow_low = 1,
   .tomorrow_weather_type = WeatherType_Sun},
  {.location_name = TEST_WEATHER_DB_LOCATION_RWC,
   .is_current_location = true,
   .current_temp = 60,
   .today_high = 70,
   .today_low = 50,
   .current_weather_type = WeatherType_HeavyRain,
   .current_weather_phrase = TEST_WEATHER_DB_SHORT_PHRASE_HEAVY_RAIN,
   .tomorrow_high = 70,
   .tomorrow_low = 60,
   .tomorrow_weather_type = WeatherType_PartlyCloudy}
};

static void prv_assert_forecast_equal(const WeatherLocationForecast *to_check,
                                      const WeatherLocationForecast *original) {
  pbl_test_assert_str_eq(to_check->location_name, original->location_name);
  pbl_test_assert_eq((bool)(to_check->is_current_location), (bool)(original->is_current_location));
  pbl_test_assert_eq(to_check->current_temp, original->current_temp);
  pbl_test_assert_eq(to_check->today_high, original->today_high);
  pbl_test_assert_eq(to_check->today_low, original->today_low);
  pbl_test_assert_eq(to_check->current_weather_type, original->current_weather_type);
  pbl_test_assert_str_eq(to_check->current_weather_phrase, original->current_weather_phrase);
  pbl_test_assert_eq(to_check->tomorrow_high, original->tomorrow_high);
  pbl_test_assert_eq(to_check->tomorrow_low, original->tomorrow_low);
  pbl_test_assert_eq(to_check->tomorrow_weather_type, original->tomorrow_weather_type);
}

PBL_TEST(weather_service, get_data_for_all_locations) {
  size_t count_out;
  WeatherDataListNode *head = weather_service_locations_list_create(&count_out);
  WeatherLocationID id = 0;

  WeatherDataListNode *current = head;
  while (current) {
    pbl_test_assert_eq(current->id, id);
    prv_assert_forecast_equal(&current->forecast, &s_forecasts[id]);
    id++;
    current = (WeatherDataListNode *)current->node.next;
  }

  pbl_test_assert_eq(count_out, 4);
  pbl_test_assert_eq(id, 4);

  weather_service_locations_list_destroy(head);
}

PBL_TEST(weather_service, get_default_location_forecast_from_weather_db_update) {
  WeatherLocationForecast *forecast = weather_service_create_default_forecast();
  // no blob db events were fired during unit test, therefore forecast cache never updated
  pbl_test_assert(!forecast);

  const int default_location_index = 0;
  const WeatherDBKey *default_location_key = weather_shared_data_get_key(default_location_index);

  const PebbleBlobDBEvent insert_event = {
    .db_id = BlobDBIdWeather,
    .type = BlobDBEventTypeInsert,
    .key = (uint8_t *)default_location_key,
    .key_len = sizeof(WeatherDBKey),
  };

  prv_blob_db_changed(insert_event);
  forecast = weather_service_create_default_forecast();

  pbl_test_assert(forecast);
  prv_assert_forecast_equal(forecast, &s_forecasts[0]);
  weather_service_destroy_default_forecast(forecast);

  weather_db_flush();
  const PebbleBlobDBEvent flush_event = {
    .db_id = BlobDBIdWeather,
    .type = BlobDBEventTypeFlush,
    .key = nullptr,
    .key_len = 0,
  };

  prv_blob_db_changed(flush_event);
  forecast = weather_service_create_default_forecast();
  pbl_test_assert(!forecast);
}

PBL_TEST(weather_service, get_default_location_forecast_from_watch_app_prefs_db_update) {
  WeatherLocationForecast *forecast = weather_service_create_default_forecast();
  // no blob db events were fired during unit test, therefore forecast cache never updated
  pbl_test_assert(!forecast);

  const PebbleBlobDBEvent insert_event = {
    .db_id = BlobDBIdWatchAppPrefs,
    .type = BlobDBEventTypeInsert,
    .key = (uint8_t *)PREF_KEY_WEATHER_APP,
    .key_len = sizeof(PREF_KEY_WEATHER_APP),
  };

  prv_blob_db_changed(insert_event);
  forecast = weather_service_create_default_forecast();

  pbl_test_assert(forecast);
  prv_assert_forecast_equal(forecast, &s_forecasts[0]);
  weather_service_destroy_default_forecast(forecast);
}

PBL_TEST(weather_service, default_forecast_survives_a_record_growing_mid_read) {
  const int default_location_index = 0;
  const WeatherDBKey *key = weather_shared_data_get_key(default_location_index);

  // The default location's record again, with a longer phrase
  const char *name = weather_shared_data_get_entry_name(default_location_index);
  const char *phrase = "Sunny with a longer phrase";
  const size_t data_size = strlen(name) + strlen(phrase) + 2 * sizeof(uint16_t);
  const size_t grown_size = sizeof(WeatherDBEntry) + data_size;
  pbl_test_assert(grown_size > weather_shared_data_get_entry_size(default_location_index));
  WeatherDBEntry *grown = pbl_zalloc_check(grown_size);
  *grown = *weather_shared_data_get_entry(default_location_index);
  grown->pstring16s.data_size = data_size;
  weather_shared_data_write_strings(&grown->pstring16s, name, phrase);

  // It lands right after the cache has taken the old record's length: the DB's mutex is the
  // last one weather_db_get_len() unlocks
  pbl_test_assert(weather_db_get_len((uint8_t *)key, sizeof(WeatherDBKey)) > 0);
  s_write_on_unlock_mutex = s_last_unlocked;
  s_write_on_unlock_key = key;
  s_write_on_unlock_size = grown_size;
  s_write_on_unlock_entry = grown;

  const PebbleBlobDBEvent insert_event = {
    .db_id = BlobDBIdWeather,
    .type = BlobDBEventTypeInsert,
    .key = (uint8_t *)key,
    .key_len = sizeof(WeatherDBKey),
  };
  prv_blob_db_changed(insert_event);
  pbl_test_assert(!s_write_on_unlock_entry); // written

  WeatherLocationForecast *forecast = weather_service_create_default_forecast();
  pbl_test_assert(forecast);
  pbl_test_assert_str_eq(forecast->current_weather_phrase, phrase);
  weather_service_destroy_default_forecast(forecast);
  pbl_free(grown);
}

// The phone sends the update time as 32 bits; it is placed relative to the current time
PBL_TEST(weather_service, update_time_past_2106) {
  weather_shared_data_cleanup();
  // 2200-01-01T12:00:00+00:00
  const time_t now = 7258161600LL;
  weather_shared_data_init_at(now);

  size_t count_out;
  WeatherDataListNode *head = weather_service_locations_list_create(&count_out);
  pbl_test_assert_eq(count_out, 4);
  for (WeatherDataListNode *current = head; current;
       current = (WeatherDataListNode *)current->node.next) {
    pbl_test_assert(current->forecast.time_updated_utc == now);
  }
  weather_service_locations_list_destroy(head);
}

// Replaces the DB content with one record and tells the service about it
static void prv_write_only_record(bool is_current_location, int16_t lat_e2, int16_t lon_e2) {
  const WeatherDBEntry *base = weather_shared_data_get_entry(0);
  const size_t size = weather_shared_data_get_entry_size(0);
  WeatherDBEntry *entry = pbl_malloc_check(size);
  memcpy(entry, base, size);
  entry->is_current_location = is_current_location;
  entry->latitude_e2 = lat_e2;
  entry->longitude_e2 = lon_e2;

  const WeatherDBKey *key = weather_shared_data_get_key(0);
  pbl_test_assert_eq(0, weather_db_flush());
  pbl_test_assert_eq(
      0, weather_db_insert((uint8_t *)key, sizeof(WeatherDBKey), (uint8_t *)entry, size));
  pbl_free(entry);

  prv_blob_db_changed((PebbleBlobDBEvent){
    .db_id = BlobDBIdWeather,
    .type = BlobDBEventTypeInsert,
    .key = (uint8_t *)key,
    .key_len = sizeof(WeatherDBKey),
  });
}

PBL_TEST(weather_service, current_location_reaches_backlight) {
  prv_write_only_record(true /* current */, 5151, -13);
  pbl_test_assert(s_location_valid);
  pbl_test_assert_eq(s_latitude_e2, 5151);
  pbl_test_assert_eq(s_longitude_e2, -13);
}

PBL_TEST(weather_service, saved_location_is_not_used_by_backlight) {
  prv_write_only_record(true /* current */, 5151, -13);
  prv_write_only_record(false /* current */, 5151, -13);
  pbl_test_assert(!s_location_valid);
}

PBL_TEST(weather_service, unknown_coordinates_are_not_used_by_backlight) {
  prv_write_only_record(true /* current */, INT16_MIN, INT16_MIN);
  pbl_test_assert(!s_location_valid);
}
