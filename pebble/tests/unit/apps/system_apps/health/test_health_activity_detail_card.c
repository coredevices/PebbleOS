/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_health_app_includes.h"

#include <apps/normal/system/health/activity_detail_card.h>
#include <apps/normal/system/health/data.h>
#include <apps/normal/system/health/detail_card.h>
#include <apps/normal/system/health/progress.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/shell/system_theme.h>

bool workout_service_is_workout_type_supported(ActivitySessionType type) {
  return type >= ActivitySessionType_Walk && type < ActivitySessionTypeCount;
}

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(health_activity_detail_card) {
  // Setup graphics context
  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  framebuffer_clear(&s_fb);
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
  s_app_state_get_graphics_context = &s_ctx.gcontext;

  // Setup resources
  fake_spi_flash_init(0 /* offset */, 0x1000000 /* length */);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();

  // Setup content indicator
  ContentIndicatorsBuffer *buffer = content_indicator_get_current_buffer();
  content_indicator_init_buffer(buffer);
}

PBL_TEST_TEARDOWN(health_activity_detail_card) {
}

// Helpers
//////////////////////

static Window *prv_create_card_and_render(HealthData *health_data) {
  Window *window = health_activity_detail_card_create(health_data);
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
  return window;
}

//! Pages down to the given page, as the down button would
static void prv_show_page(HealthDetailCard *card, int page) {
  scroll_layer_set_content_offset(&card->scroll_layer, GPoint(0, -page * PBL_DISPLAY_HEIGHT),
                                  false);
}

//! Pages down to the last page
static void prv_show_last_page(HealthDetailCard *card) {
  const int16_t content_h = scroll_layer_get_content_size(&card->scroll_layer).h;
  prv_show_page(card, (content_h / PBL_DISPLAY_HEIGHT) - 1);
}

static const HealthData s_step_data = {
  .step_data = {600, 900, 700, 1200, 1400, 1300, 1000},
  .monthly_step_average = 1000,
};

// Tests
//////////////////////

PBL_TEST(health_activity_detail_card, render_no_data) {
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_current_calories_and_distance) {
  HealthData health_data = {
    .current_calories = 123,
    .current_distance_meters = 4000,
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_large_calories_and_distance) {
  HealthData health_data = {
    .current_calories = 2345,
    .current_distance_meters = 23400,
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_no_calories) {
  HealthData health_data = {
    .current_calories = 0,
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_no_distance) {
  HealthData health_data = {
    .current_distance_meters = 0,
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_step_data) {
  HealthData health_data = s_step_data;

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&health_data);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_day_label_no_steps) {
  HealthData health_data = {
    .step_data = {600, 0, 700},
    .monthly_step_average = 1000,
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&health_data);

  prv_show_last_page(card);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_activity_detail_card, render_step_data_page_2) {
  HealthData health_data = s_step_data;

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&health_data);

  prv_show_page(card, 1);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

// Black-and-white screens are drawn light and inverted as a whole
PBL_TEST(health_activity_detail_card, bw_dark_mode) {
#if PBL_BW
  system_theme_set_dark_mode(true);
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
  system_theme_set_dark_mode(false);
#endif
}

PBL_TEST(health_activity_detail_card, render_workouts) {
  HealthData health_data = s_step_data;
  // More workouts than fit, so the oldest ones are dropped, with the oldest of all listed first
  const ActivitySession sessions[] = {
    {.type = ActivitySessionType_Sleep, .start_utc = 1000, .length_min = 480},
    {.type = ActivitySessionType_Walk,
     .start_utc = 21600,
     .length_min = 15,
     .manual = true,
     .step_data.active_kcalories = 52},
    {.type = ActivitySessionType_Walk,
     .start_utc = 27000,
     .length_min = 24,
     .manual = true,
     .step_data.active_kcalories = 96},
    {.type = ActivitySessionType_Open,
     .start_utc = 61200,
     .length_min = 72,
     .manual = true,
     .step_data.active_kcalories = 431},
    // Detected by the watch, so left out
    {.type = ActivitySessionType_Walk,
     .start_utc = 64800,
     .length_min = 31,
     .step_data.active_kcalories = 120},
    {.type = ActivitySessionType_Run,
     .start_utc = 43200,
     .length_min = 35,
     .manual = true,
     .step_data.active_kcalories = 208},
    {.type = ActivitySessionType_Open,
     .start_utc = 34200,
     .length_min = 20,
     .manual = true,
     .step_data.active_kcalories = 88},
    {.type = ActivitySessionType_Run,
     .start_utc = 52200,
     .length_min = 48,
     .manual = true,
     .step_data.active_kcalories = 312},
    {.type = ActivitySessionType_Walk,
     .start_utc = 70000,
     .length_min = 5,
     .manual = true,
     .ongoing = true},
  };
  health_data.num_activity_sessions = PBL_ARRAY_SIZE(sessions);
  memcpy(health_data.activity_sessions, sessions, sizeof(sessions));

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&health_data);
  prv_show_last_page(card);
  window_render(&card->window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
