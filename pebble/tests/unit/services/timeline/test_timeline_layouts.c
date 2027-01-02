/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/apps/system/timeline/pin_window.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/timeline/sports_layout.h>
#include <pebble/services/timeline/weather_layout.h>
#include <pebble/shell/system_theme.h>

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_pfs.h>
#include <support/fixtures/load_test_resources.h>
#include <support/fixtures/screen_grid.h>

bool property_animation_init(PropertyAnimation *animation,
                             const PropertyAnimationImplementation *implementation, void *subject,
                             void *from_value, void *to_value) {
  if (!animation) {
    return false;
  }

  PropertyAnimationPrivate *animation_private = (PropertyAnimationPrivate *)animation;
  *animation_private = (PropertyAnimationPrivate){
    .animation.implementation = (const AnimationImplementation *)implementation,
    .subject = subject,
  };

  if (from_value) {
    animation_private->values.from.int16 = *(int16_t *)from_value;
  }

  if (to_value) {
    animation_private->values.to.int16 = *(int16_t *)to_value;
  }

  return true;
}

void clock_get_friendly_date(char *buffer, int buf_size, time_t timestamp) {
  if (buffer) {
    strncpy(buffer, "Today", buf_size);
    buffer[buf_size - 1] = '\0';
  }
}

void clock_get_since_time(char *buffer, int buf_size, time_t timestamp) {
  if (buffer) {
    strncpy(buffer, "15 minutes ago", buf_size);
    buffer[buf_size - 1] = '\0';
  }
}

void clock_get_until_time_capitalized(char *buffer, int buf_size, time_t timestamp,
                                      int max_relative_hrs) {
  if (buffer) {
    strncpy(buffer, "IN 2 HOURS", buf_size);
    buffer[buf_size - 1] = '\0';
  }
}

const char *alarm_get_string_for_kind(AlarmKind kind, bool all_caps) {
  return all_caps ? "WEEKDAYS" : "Weekdays";
}

// Stubs
/////////////////////

// Helper Functions
/////////////////////

#include <graphics/util.h>

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer *fb = nullptr;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(timeline_layouts) {
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});

  const GContextInitializationMode context_init_mode = GContextInitializationMode_System;
  graphics_text_context_init(&s_ctx, fb, context_init_mode);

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

PBL_TEST_TEARDOWN(timeline_layouts) {
  system_theme_set_dark_mode(false);
  free(fb);
  system_theme_set_content_size(PreferredContentSizeDefault);
}

// Helpers
//////////////////////

void prv_handle_down_click(ClickRecognizerRef recognizer, void *context);

static void prv_render_layout(LayoutId layout_id, time_t timestamp, uint16_t duration_m,
                              const AttributeList *attr_list, size_t num_down_clicks) {
  PBL_ASSERTN(attr_list);

  TimelineItem item = (TimelineItem){
    .header =
        (CommonTimelineItemHeader){
          .timestamp = timestamp,
          .duration = duration_m,
          .layout = layout_id,
          .type = TimelineItemTypePin,
        },
    .attr_list = *attr_list,
  };

  TimelinePinWindow pin_window = (TimelinePinWindow){};
  timeline_pin_window_init(&pin_window, &item, pbl_realtime());
  Window *window = &pin_window.window;

  window_set_on_screen(window, true, true);

  for (int i = 0; i < num_down_clicks; i++) {
    prv_handle_down_click(nullptr, &pin_window.item_detail_layer);

    // Aint nobody got time for animations; advance the scrolling property animation to completion
    int16_t to = 0;
    if (property_animation_get_to_int16(pin_window.item_detail_layer.animation, &to)) {
      pin_window.item_detail_layer.scroll_offset_pixels = to;
    }
  }

  window_render(window, &s_ctx.gcontext);
}

typedef struct TimelineLayoutTestConfig {
  LayoutId layout_id;
  const char *title;
  const char *subtitle;
  const char *location_name;
  const char *body;
  TimelineResourceId icon_timeline_res_id;
  WeatherTimeType weather_time_type;
  uint8_t weather_pin_kind;
  time_t timestamp;
  uint16_t duration_m;
} TimelineLayoutTestConfig;

static void prv_construct_and_render_layout(const TimelineLayoutTestConfig *config,
                                            size_t num_down_clicks) {
  if (!config) {
    return;
  }

  AttributeList attr_list = (AttributeList){};
  if (config->title) {
    attribute_list_add_cstring(&attr_list, AttributeIdTitle, config->title);
  }
  if (config->subtitle) {
    attribute_list_add_cstring(&attr_list, AttributeIdSubtitle, config->subtitle);
  }
  if (config->location_name) {
    attribute_list_add_cstring(&attr_list, AttributeIdLocationName, config->location_name);
  }
  if (config->body) {
    attribute_list_add_cstring(&attr_list, AttributeIdBody, config->body);
  }
  if (config->icon_timeline_res_id != TIMELINE_RESOURCE_INVALID) {
    attribute_list_add_resource_id(&attr_list, AttributeIdIconPin, config->icon_timeline_res_id);
  }
  attribute_list_add_uint8(&attr_list, AttributeIdDisplayTime, config->weather_time_type);
  if (config->weather_pin_kind) {
    attribute_list_add_uint8(&attr_list, AttributeIdWeatherPinKind, config->weather_pin_kind);
  }
  // Just need to put something here so our mocked clock_get_since_time() gets called
  attribute_list_add_uint32(&attr_list, AttributeIdLastUpdated, 1337);

  prv_render_layout(config->layout_id, config->timestamp, config->duration_m, &attr_list,
                    num_down_clicks);

  attribute_list_destroy_list(&attr_list);
}

// Content size grids
//////////////////////

typedef void (*RenderPageCallback)(const void *context, size_t num_down_clicks);

//! Checks the first pages in one image: a row per page, a column per content size from Small
static void prv_check_pages_for_each_size(RenderPageCallback render, const void *context,
                                          size_t num_pages, const char *pbi_file) {
  ScreenGrid grid;
  screen_grid_init(&grid, num_pages);
  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    system_theme_set_content_size(size);
    for (size_t page = 0; page < num_pages; page++) {
      render(context, page);
      screen_grid_add(&grid, &s_ctx.gcontext, size, page);
    }
  }

  screen_grid_check(&grid, pbi_file);
}

static void prv_render_config_page(const void *context, size_t num_down_clicks) {
  prv_construct_and_render_layout(context, num_down_clicks);
}

// Tests
//////////////////////

PBL_TEST(timeline_layouts, generic) {
  const TimelineLayoutTestConfig config = (TimelineLayoutTestConfig){
    .layout_id = LayoutIdGeneric,
    .title = "Delfina Pizza",
    .subtitle = "Open Table Reservation",
    .location_name = "145 Williams\nJohn Ave, Palo Alto",
    .body = "Body message",
    .icon_timeline_res_id = TIMELINE_RESOURCE_DINNER_RESERVATION,
  };

  prv_construct_and_render_layout(&config, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(peek)));

  prv_construct_and_render_layout(&config, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(details1)));

  // Round only needs to scroll down once to see everything
#if !PBL_ROUND
  prv_construct_and_render_layout(&config, 2);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(details2)));
#endif
}

static const TimelineLayoutTestConfig s_generic_config = {
  .layout_id = LayoutIdGeneric,
  .title = "Delfina Pizza",
  .subtitle = "Open Table Reservation",
  .location_name = "145 Williams\nJohn Ave, Palo Alto",
  .body = "Body message",
  .icon_timeline_res_id = TIMELINE_RESOURCE_DINNER_RESERVATION,
};

PBL_TEST(timeline_layouts, content_sizes_generic) {
  prv_check_pages_for_each_size(prv_render_config_page, &s_generic_config, 2, TEST_PBI_FILE);
}

static const TimelineLayoutTestConfig s_calendar_config = {
  .layout_id = LayoutIdCalendar,
  .title = "Design Review Meeting",
  .location_name = "Batavia, Palo Alto",
  .body = "Bring the latest mockups",
  .icon_timeline_res_id = TIMELINE_RESOURCE_TIMELINE_CALENDAR,
};

PBL_TEST(timeline_layouts, content_sizes_calendar) {
  prv_check_pages_for_each_size(prv_render_config_page, &s_calendar_config, 2, TEST_PBI_FILE);
}

static const TimelineLayoutTestConfig s_calendar_multi_day_config = {
  .layout_id = LayoutIdCalendar,
  .title = "Design Offsite",
  .location_name = "Batavia, Palo Alto",
  .body = "Bring the latest mockups",
  .icon_timeline_res_id = TIMELINE_RESOURCE_TIMELINE_CALENDAR,
  // 10:00 AM January 1 to 10:00 AM January 4, so the details show start and end dates
  .timestamp = 10 * PBL_SEC_PER_HOUR,
  .duration_m = 3 * PBL_MIN_PER_DAY,
};

//! Renders the peek and the third page, which shows both dates even when they wrap
static void prv_render_multi_day_page(const void *context, size_t page) {
  prv_construct_and_render_layout(context, page ? 2 : 0);
}

PBL_TEST(timeline_layouts, content_sizes_calendar_multi_day) {
  prv_check_pages_for_each_size(prv_render_multi_day_page, &s_calendar_multi_day_config, 2,
                                TEST_PBI_FILE);
}

static const TimelineLayoutTestConfig s_alarm_config = {
  .layout_id = LayoutIdAlarm,
  .title = "Alarm",
  .subtitle = "Weekdays",
  .icon_timeline_res_id = TIMELINE_RESOURCE_ALARM_CLOCK,
};

PBL_TEST(timeline_layouts, content_sizes_alarm) {
  // The alarm card fits on one page
  prv_check_pages_for_each_size(prv_render_config_page, &s_alarm_config, 1, TEST_PBI_FILE);
}

PBL_TEST(timeline_layouts, weather) {
  const TimelineLayoutTestConfig config = (TimelineLayoutTestConfig){
    .layout_id = LayoutIdWeather,
    .title = "The Greatest Sunrise Ever",
    .subtitle = "90°/60°",
    .location_name = "Redwood City",
    .body = "A clear sky. Low around 60F.",
    .icon_timeline_res_id = TIMELINE_RESOURCE_PARTLY_CLOUDY,
    .weather_time_type = WeatherTimeType_Pin,
  };

  prv_construct_and_render_layout(&config, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(peek)));

  prv_construct_and_render_layout(&config, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(details1)));

  // Round needs to scroll down one more time to see everything
#if PBL_ROUND
  prv_construct_and_render_layout(&config, 2);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(details2)));
#endif
}

static const TimelineLayoutTestConfig s_weather_config = {
  .layout_id = LayoutIdWeather,
  .title = "The Greatest Sunrise Ever",
  .subtitle = "90°/60°",
  .location_name = "Redwood City",
  .body = "A clear sky. Low around 60F.",
  .icon_timeline_res_id = TIMELINE_RESOURCE_PARTLY_CLOUDY,
  .weather_time_type = WeatherTimeType_Pin,
};

PBL_TEST(timeline_layouts, content_sizes_weather) {
  prv_check_pages_for_each_size(prv_render_config_page, &s_weather_config, 2, TEST_PBI_FILE);
}

PBL_TEST(timeline_layouts, weather_city_clears_page_arrow) {
  static const char *const locations[] = {"Las Vegas", "Llanfairpwllgwyngyll, Wales"};
  const size_t arrow_height = TIMELINE_CARD_ARROW_HEIGHT + 1;
  const size_t row_size = s_ctx.gcontext.dest_bitmap.row_size_bytes;
  const size_t offset = (PBL_DISPLAY_HEIGHT - arrow_height) * row_size;
  uint8_t *expected = malloc(arrow_height * row_size);
  TimelineLayoutTestConfig config = s_weather_config;
  for (PreferredContentSize size = PreferredContentSizeDefault - 1;
       size <= PreferredContentSizeDefault + 1; size++) {
    system_theme_set_content_size(size);
    config.location_name = "";
    prv_construct_and_render_layout(&config, 0);
    memcpy(expected, s_ctx.gcontext.dest_bitmap.addr + offset, arrow_height * row_size);
    for (size_t i = 0; i < PBL_ARRAY_SIZE(locations); i++) {
      config.location_name = locations[i];
      prv_construct_and_render_layout(&config, 0);
      pbl_test_assert(
          memcmp(expected, s_ctx.gcontext.dest_bitmap.addr + offset, arrow_height * row_size) == 0);
    }
  }
  free(expected);
}

static void prv_check_renders_like(const TimelineLayoutTestConfig *config,
                                   const TimelineLayoutTestConfig *reference,
                                   size_t num_down_clicks) {
  const size_t size =
      s_ctx.gcontext.dest_bitmap.row_size_bytes * s_ctx.gcontext.dest_bitmap.bounds.size.h;
  uint8_t *expected = malloc(size);
  prv_construct_and_render_layout(reference, num_down_clicks);
  memcpy(expected, s_ctx.gcontext.dest_bitmap.addr, size);
  prv_construct_and_render_layout(config, num_down_clicks);
  pbl_test_assert(memcmp(expected, s_ctx.gcontext.dest_bitmap.addr, size) == 0);
  free(expected);
}

PBL_TEST(timeline_layouts, weather_pin_kind) {
  const TimelineLayoutTestConfig reference = (TimelineLayoutTestConfig){
    .layout_id = LayoutIdWeather,
    .title = "Sunset",
    .subtitle = "90°/60°",
    .location_name = "Redwood City",
    .body = "A clear sky. Low around 60F.",
    .icon_timeline_res_id = TIMELINE_RESOURCE_PARTLY_CLOUDY,
    .weather_time_type = WeatherTimeType_Pin,
  };

  TimelineLayoutTestConfig with_kind = reference;
  with_kind.title = "Ignored title";
  with_kind.weather_pin_kind = WeatherPinKind_Sunset;
  prv_check_renders_like(&with_kind, &reference, 0);
  prv_check_renders_like(&with_kind, &reference, 1);

  TimelineLayoutTestConfig unknown_kind = reference;
  unknown_kind.weather_pin_kind = 0xFF;
  prv_check_renders_like(&unknown_kind, &reference, 0);
  prv_check_renders_like(&unknown_kind, &reference, 1);
}

static void prv_construct_and_render_sports_layout(GameState state, size_t num_down_clicks) {
  AttributeList attr_list = (AttributeList){};
  attribute_list_add_cstring(&attr_list, AttributeIdTitle, "Warriors at Bulls");
  attribute_list_add_uint8(&attr_list, AttributeIdSportsGameState, state);
  attribute_list_add_cstring(&attr_list, AttributeIdNameAway, "GSW");
  attribute_list_add_cstring(&attr_list, AttributeIdNameHome, "CHI");
  if (state == GameStatePreGame) {
    attribute_list_add_cstring(&attr_list, AttributeIdRecordAway, "42-18");
    attribute_list_add_cstring(&attr_list, AttributeIdRecordHome, "35-25");
    attribute_list_add_cstring(&attr_list, AttributeIdBody, "United Center, Chicago");
  } else {
    attribute_list_add_cstring(&attr_list, AttributeIdSubtitle, "Q3 - 4:12");
    attribute_list_add_cstring(&attr_list, AttributeIdScoreAway, "78");
    attribute_list_add_cstring(&attr_list, AttributeIdScoreHome, "81");
    attribute_list_add_cstring(&attr_list, AttributeIdBody, "Curry 3pt Shot: Made");
  }
  attribute_list_add_cstring(&attr_list, AttributeIdBroadcaster, "ESPN");
  attribute_list_add_uint32(&attr_list, AttributeIdLastUpdated, 1337);

  prv_render_layout(LayoutIdSports, 0, 0, &attr_list, num_down_clicks);

  attribute_list_destroy_list(&attr_list);
}

PBL_TEST(timeline_layouts, sports_pregame) {
  prv_construct_and_render_sports_layout(GameStatePreGame, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(peek)));

  prv_construct_and_render_sports_layout(GameStatePreGame, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(details1)));
}

PBL_TEST(timeline_layouts, sports_ingame) {
  prv_construct_and_render_sports_layout(GameStateInGame, 0);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(peek)));

  prv_construct_and_render_sports_layout(GameStateInGame, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(details1)));
}

static void prv_render_sports_page(const void *context, size_t num_down_clicks) {
  prv_construct_and_render_sports_layout(*(const GameState *)context, num_down_clicks);
}

PBL_TEST(timeline_layouts, content_sizes_sports_pregame) {
  const GameState state = GameStatePreGame;
  prv_check_pages_for_each_size(prv_render_sports_page, &state, 2, TEST_PBI_FILE);
}

PBL_TEST(timeline_layouts, content_sizes_sports_ingame) {
  const GameState state = GameStateInGame;
  prv_check_pages_for_each_size(prv_render_sports_page, &state, 2, TEST_PBI_FILE);
}

// Dark mode
//////////////////////

PBL_TEST(timeline_layouts, dark_default_colors) {
  system_theme_set_dark_mode(true);
  prv_render_config_page(&s_generic_config, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(generic)));
  prv_render_config_page(&s_weather_config, 1);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE_X(weather)));
}
