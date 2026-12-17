/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/util/buffer.h>
#include <pbl/util/hash.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/content_indicator.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/dialogs/simple_dialog.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_pbl_std.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

// Stubs
/////////////////////

// Helper Functions
/////////////////////

#include <graphics/test_graphics.h>
#include <graphics/util.h>

// Included LAST: this drags in pebble_compat.h, whose function-like macros
// (SDK->firmware name remaps) would otherwise rewrite the stub headers above.
// Undo the libc remaps the harness itself needs.
#include <apps/normal/system/weather/weather_app_layout.h>
#include <apps/normal/system/weather/weather_math.h>
#include <apps/normal/system/weather/weather_sun.h>
#undef malloc
#undef calloc
#undef free
#undef time
#undef localtime
#undef resource_size
#undef resource_get_handle
#undef resource_load

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer *fb = nullptr;

// {msgid, translation} pairs ending in {NULL}, for the tests that need one. Other strings
// come back as their msgid.
static const char *const (*s_translations)[2];

const char *pbl_i18n_get(const char *msgid, const void *owner) {
  for (const char *const(*t)[2] = s_translations; t && (*t)[0]; t++) {
    if (strcmp((*t)[0], msgid) == 0)
      return (*t)[1];
  }
  const char *message = strchr(msgid, '\4'); // skip a context
  return message ? message + 1 : msgid;
}

KinoReel *kino_reel_morph_square_create(KinoReel *from_reel, bool take_ownership) {
  return from_reel;
}

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

static UnitsDistance s_units_distance;
static UnitsWind s_units_wind;

UnitsDistance shell_prefs_get_units_distance(void) {
  return s_units_distance;
}

UnitsWind shell_prefs_get_units_wind(void) {
  return s_units_wind;
}

static UnitsTemperature s_units_temperature;

UnitsTemperature shell_prefs_get_units_temperature(void) {
  if (s_units_temperature == UnitsTemperature_FromDistance) {
    return (s_units_distance == UnitsDistance_Miles) ? UnitsTemperature_Fahrenheit
                                                     : UnitsTemperature_Celsius;
  }
  return s_units_temperature;
}

PBL_TEST_SETUP(weather_app_layout) {
  s_translations = nullptr;
  s_units_distance = UnitsDistance_Miles;
  s_units_wind = UnitsWind_Mph;
  s_units_temperature = UnitsTemperature_FromDistance;

  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});

  const GContextInitializationMode context_init_mode = GContextInitializationMode_System;
  graphics_text_context_init(&s_ctx, fb, context_init_mode);
  // The layout measures text via app_graphics_text_layout_get_content_size,
  // which draws its context from app_state.
  s_app_state_get_graphics_context = &s_ctx.gcontext;

  framebuffer_clear(fb);

  // Setup resources
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);

  resource_init();

  ContentIndicatorsBuffer *buffer = content_indicator_get_current_buffer();
  content_indicator_init_buffer(buffer);
}

PBL_TEST_TEARDOWN(weather_app_layout) {
  free(fb);
}

// Helpers
//////////////////////

// The data source mirrors the synced current_* fields into the current-hour
// fields when a record carries no hourly block — the layout expects both.
static void prv_mirror_current_hour(WeatherAppForecast *forecast) {
  forecast->current_type_now = forecast->current_weather_type;
  forecast->current_temp_now = forecast->current_temp;
  forecast->current_phrase_now = forecast->current_weather_phrase;
}

static void prv_create_layout_and_render(WeatherAppForecast *today, WeatherAppForecast *next) {
  prv_mirror_current_hour(today);
  if (next) {
    prv_mirror_current_hour(next);
  }

  Window window;
  WeatherAppLayout layout = {};
  window_init(&window, WINDOW_NAME("Weather"));
  weather_app_layout_init(&layout, &s_ctx.gcontext.dest_bitmap.bounds);
  weather_app_layout_set_data(&layout, today, next);
  window_set_user_data(&window, &layout);

  Layer *window_root_layer = window_get_root_layer(&window);
  layer_add_child(window_root_layer, layout.root_layer);
  window_set_on_screen(&window, true, true);
  window_render(&window, &s_ctx.gcontext);
}

// Tests
//////////////////////

PBL_TEST(weather_app_layout, render_palo_alto) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 68,
    .today_high = 68,
    .today_low = 58,
    .today_uv = 5,
    .today_uv_now = 5,
    .today_precip_mm = 20,
    .today_wind_mph = 8,
    .today_wind_dir_deg = 270,
    .today_feels = 66,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 62,
    .today_high = 62,
    .today_low = 52,
    .current_weather_type = WeatherType_PartlyCloudy,
    .current_weather_phrase = "Partly Cloudy",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_wind_meters_per_second) {
  s_units_distance = UnitsDistance_KM;
  s_units_wind = UnitsWind_MetersPerSecond;
  WeatherAppForecast today = {
    .location_name = "BARCELONA",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 21,
    .today_high = 24,
    .today_low = 17,
    .today_uv = 5,
    .today_uv_now = 5,
    .today_precip_mm = 20,
    .today_wind_mph = 22,
    .today_wind_dir_deg = 135,
    .today_feels = 21,
    .current_weather_type = WeatherType_PartlyCloudy,
    .current_weather_phrase = "Partly Cloudy",
  };
  WeatherAppForecast next = {
    .location_name = "BARCELONA",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 19,
    .today_high = 22,
    .today_low = 16,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_celsius_with_miles) {
  s_units_distance = UnitsDistance_Miles;
  s_units_temperature = UnitsTemperature_Celsius;
  WeatherAppForecast today = {
    .location_name = "LONDON",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 22,
    .today_high = 24,
    .today_low = 15,
    .today_uv = 5,
    .today_uv_now = 5,
    .today_precip_mm = 20,
    .today_wind_mph = 8,
    .today_wind_dir_deg = 270,
    .today_feels = 22,
    .current_weather_type = WeatherType_PartlyCloudy,
    .current_weather_phrase = "Partly Cloudy",
  };
  WeatherAppForecast next = {
    .location_name = "LONDON",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 20,
    .today_high = 21,
    .today_low = 14,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_long_strings_test(bool is_current_location) {
  WeatherAppForecast today = {
    .location_name = "QWERTYUIO ASEDDFFGHHJ",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .is_current_location = is_current_location,
    .current_temp = 68,
    .today_high = 68,
    .today_low = 58,
    .current_weather_type = WeatherType_PartlyCloudy,
    .current_weather_phrase = "Cloudy with 90% chance of meatballs",
  };
  WeatherAppForecast next = {
    .location_name = "QWERTYUIO ASEDDFFGHHJ",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .is_current_location = is_current_location,
    .current_temp = 62,
    .today_high = 62,
    .today_low = 52,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };

  prv_create_layout_and_render(&today, &next);
}

PBL_TEST(weather_app_layout, render_longer_strings) {
  const bool is_current_location = false;
  prv_render_long_strings_test(is_current_location);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_longer_strings_for_current_location) {
  const bool is_current_location = true;
  prv_render_long_strings_test(is_current_location);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_large_numbers) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -88,
    .today_high = -88,
    .today_low = -88,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -99,
    .today_high = -99,
    .today_low = -99,
    .current_weather_type = WeatherType_PartlyCloudy,
    .current_weather_phrase = "Partly Cloudy",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_cloudy_light_snow) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -88,
    .today_high = -88,
    .today_low = -88,
    .current_weather_type = WeatherType_CloudyDay,
    .current_weather_phrase = "Cloudy",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -99,
    .today_high = -99,
    .today_low = -99,
    .current_weather_type = WeatherType_LightSnow,
    .current_weather_phrase = "Light Snow",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_light_rain_heavy_rain) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -88,
    .today_high = -88,
    .today_low = -88,
    .current_weather_type = WeatherType_LightRain,
    .current_weather_phrase = "Light Rain",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -99,
    .today_high = -99,
    .today_low = -99,
    .current_weather_type = WeatherType_HeavyRain,
    .current_weather_phrase = "Heavy Rain",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_generic_generic) {
  WeatherAppForecast today = {
    .location_name = "HOUSTON",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 110,
    .today_high = 120,
    .today_low = 85,
    .current_weather_type = WeatherType_Generic,
    .current_weather_phrase = "Humid AF",
  };
  WeatherAppForecast next = {
    .location_name = "HOUSTON",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 500,
    .today_high = 500,
    .today_low = 100,
    .current_weather_type = WeatherType_Generic,
    .current_weather_phrase = "Humid AF",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_heavy_snow_rain_snow) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -88,
    .today_high = -88,
    .today_low = -88,
    .current_weather_type = WeatherType_HeavySnow,
    .current_weather_phrase = "Heavy Snow",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = -99,
    .today_high = -99,
    .today_low = -99,
    .current_weather_type = WeatherType_RainAndSnow,
    .current_weather_phrase = "Rain and Snow",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_light_rain_summary) {
  // A light rain day with no other warning must not sign off with "All clear"
  s_units_distance = UnitsDistance_KM;
  s_units_wind = UnitsWind_KmH;
  s_units_temperature = UnitsTemperature_Celsius;
  WeatherAppForecast today = {
    .location_name = "TOKYO",
    .today_wmo = 61,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_high = 22,
    .today_low = 18,
    .today_uv = 0,
    .today_uv_now = 0,
    .today_precip_mm = 93,
    .today_wind_mph = 7,
    .today_wind_dir_deg = 45,
    .today_feels = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .current_weather_type = WeatherType_LightRain,
    .current_weather_phrase = "Light Rain",
  };
  WeatherAppForecast next = {
    .location_name = "TOKYO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 23,
    .today_high = 23,
    .today_low = 16,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_no_next_forecast) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = 68,
    .today_high = 68,
    .today_low = 58,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "Sunny",
  };

  prv_create_layout_and_render(&today, nullptr);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_all_unknown_values) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_high = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_low = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_uv = -1,
    .today_uv_now = -1,
    .today_precip_mm = -1,
    .today_wind_mph = -1,
    .today_wind_dir_deg = -1,
    .today_feels = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .current_weather_type = WeatherType_Unknown,
    .current_weather_phrase = "",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_high = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_low = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .current_weather_type = WeatherType_Unknown,
    .current_weather_phrase = "",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_some_unknown_values) {
  WeatherAppForecast today = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_high = 99,
    .today_low = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_uv = -1,
    .today_precip_mm = -1,
    .today_wind_mph = -1,
    .current_weather_type = WeatherType_Sun,
    .current_weather_phrase = "",
  };
  WeatherAppForecast next = {
    .location_name = "PALO ALTO",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .current_temp = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_high = WEATHER_SERVICE_LOCATION_FORECAST_UNKNOWN_TEMP,
    .today_low = -99,
    .current_weather_type = WeatherType_Unknown,
    .current_weather_phrase = "",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_current_location) {
  WeatherAppForecast today = {
    .location_name = "PHILADELPHIA",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .is_current_location = true,
    .current_temp = 13,
    .today_high = 15,
    .today_low = -2,
    .current_weather_type = WeatherType_HeavySnow,
    .current_weather_phrase = "Heavy Snow",
  };
  WeatherAppForecast next = {
    .location_name = "PHILADELPHIA",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .is_current_location = true,
    .current_temp = 26,
    .today_high = 26,
    .today_low = 3,
    .current_weather_type = WeatherType_RainAndSnow,
    .current_weather_phrase = "Rain and Snow",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, render_long_current_location_name_pbl_38049) {
  WeatherAppForecast today = {
    .location_name = "DA'AN DISTRICT",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .is_current_location = true,
    .current_temp = 30,
    .today_high = 33,
    .today_low = 26,
    .current_weather_type = WeatherType_CloudyDay,
    .current_weather_phrase = "M Cloudy",
  };
  WeatherAppForecast next = {
    .location_name = "DA'AN DISTRICT",
    .today_wmo = -1,
    .today_humidity = -1,
    .today_visibility_m = -1,
    .today_precip_sum_mm = -1,
    .is_current_location = true,
    .current_temp = 34,
    .today_high = 34,
    .today_low = 26,
    .current_weather_type = WeatherType_HeavyRain,
    .current_weather_phrase = "Heavy Rain",
  };

  prv_create_layout_and_render(&today, &next);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(weather_app_layout, store_hourly_precip) {
  uint8_t hours[WEATHER_PRECIP_HOURS];
  uint8_t precip[WEATHER_PRECIP_HOURS];
  for (int i = 0; i < WEATHER_PRECIP_HOURS; i++)
    precip[i] = (uint8_t)i;
  precip[5] = 101; // more than certain
  precip[30] = WEATHER_PRECIP_UNKNOWN;
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, WEATHER_PRECIP_HOURS), 48);
  pbl_test_assert_eq(hours[4], 4);
  pbl_test_assert_eq(hours[5], WEATHER_PRECIP_UNKNOWN);
  pbl_test_assert_eq(hours[30], WEATHER_PRECIP_UNKNOWN);
  pbl_test_assert_eq(hours[47], 47);

  // A day's series after a two-day one leaves no hour of the old tomorrow behind
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, 24), 24);
  pbl_test_assert_eq(hours[23], 23);
  for (int i = 24; i < WEATHER_PRECIP_HOURS; i++)
    pbl_test_assert_eq(hours[i], WEATHER_PRECIP_UNKNOWN);

  // Less than a day is no series
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, 23), 0);
  pbl_test_assert_eq(hours[0], WEATHER_PRECIP_UNKNOWN);

  // No known hour makes the series unavailable, which takes the clock off its precipitation mode
  memset(precip, WEATHER_PRECIP_UNKNOWN, sizeof(precip));
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, WEATHER_PRECIP_HOURS), 0);
}

PBL_TEST(weather_app_layout, golden_hour_comes_before_the_sunset) {
  fake_rtc_init(0, 1781956800); // 2026-06-20 12:00 UTC
  // London on summer time: the sun is 6 degrees up most of an hour before it sets
  pbl_test_assert_eq(weather_sun_sunset_minutes(5150, -12, 60), 21 * 60 + 20);
  pbl_test_assert_eq(weather_sun_golden_minutes(5150, -12, 60), 20 * 60 + 26);
  // Quito, where the sun drops steeply: half an hour
  pbl_test_assert_eq(weather_sun_sunset_minutes(-22, -7847, -300), 18 * 60 + 18);
  pbl_test_assert_eq(weather_sun_golden_minutes(-22, -7847, -300), 17 * 60 + 48);
  // Longyearbyen keeps the sun above 6 degrees all day in June: there is no golden hour,
  // while the sunset keeps its clamped time
  pbl_test_assert_eq(weather_sun_golden_minutes(7822, 1565, 120), -1);
  pbl_test_assert(weather_sun_sunset_minutes(7822, 1565, 120) >= 0);
  // And never lifts it that high in December
  fake_rtc_init(0, 1797854400); // 2026-12-21 12:00 UTC
  pbl_test_assert_eq(weather_sun_golden_minutes(7822, 1565, 60), -1);
  pbl_test_assert_eq(weather_sun_golden_minutes(INT16_MIN, INT16_MIN, 0), -1);
}

PBL_TEST(weather_app_layout, copy_text_cuts_on_character_boundary) {
  char buf[8];
  weather_copy_text(buf, sizeof(buf), "Oslo");
  pbl_test_assert_str_eq(buf, "Oslo");
  weather_copy_text(buf, sizeof(buf), "Ottawa!"); // exactly fills the buffer
  pbl_test_assert_str_eq(buf, "Ottawa!");
  weather_copy_text(buf, sizeof(buf), "Montreal");
  pbl_test_assert_str_eq(buf, "Montrea");
  weather_copy_text(buf, sizeof(buf), "Bogot\xC3\xA1 DC"); // U+00E1 ends at the 7th byte: kept
  pbl_test_assert_str_eq(buf, "Bogot\xC3\xA1");
  weather_copy_text(buf, sizeof(buf), "Malm\xC3\xB6\xC3\xA9x"); // U+00E9 would straddle the end
  pbl_test_assert_str_eq(buf, "Malm\xC3\xB6");
  weather_copy_text(buf, sizeof(buf), "Tok\xE6\x9D\xB1\xE4\xBA\xAC"); // U+4EAC would be cut
  pbl_test_assert_str_eq(buf, "Tok\xE6\x9D\xB1");
  weather_copy_text(buf, sizeof(buf),
                    "\x80\x80\x80\x80\x80\x80\x80\x80\x80"); // continuation bytes only
  pbl_test_assert_str_eq(buf, "");
  weather_copy_text(buf, sizeof(buf), nullptr);
  pbl_test_assert_str_eq(buf, "");
  char one[1] = {'x'};
  weather_copy_text(one, sizeof(one), "Lima");
  pbl_test_assert_str_eq(one, "");
}

PBL_TEST(weather_app_layout, uv_value_does_not_depend_on_the_translation) {
  char text[32];
  char value[8];
  weather_app_layout_format_uv(7, nullptr, text, sizeof(text), value, sizeof(value));
  pbl_test_assert_str_eq(text, "UV 7");
  pbl_test_assert_str_eq(value, "7");
  weather_app_layout_format_uv(-1, nullptr, text, sizeof(text), value, sizeof(value));
  pbl_test_assert_str_eq(text, "UV --");
  pbl_test_assert_str_eq(value, "--");

  // The value first, and a label longer than the English one
  static const char *const value_first[][2] = {
    {"UV %d", "%d \xC3\x8Dndice UV"},
    {nullptr},
  };
  s_translations = value_first;
  weather_app_layout_format_uv(11, nullptr, text, sizeof(text), value, sizeof(value));
  pbl_test_assert_str_eq(text, "11 \xC3\x8Dndice UV");
  pbl_test_assert_str_eq(value, "11");
}
