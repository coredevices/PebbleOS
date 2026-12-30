/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_health_app_includes.h"

#include <pbl/util/units.h>

#include <apps/normal/system/health/data.h>
#include <apps/normal/system/health/detail_card.h>
#include <apps/normal/system/health/sleep_detail_card.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/shell/system_theme.h>

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(health_sleep_detail_card) {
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

PBL_TEST_TEARDOWN(health_sleep_detail_card) {
}

// Helpers
//////////////////////

// static void prv_create_card_and_render(HealthData *health_data) {
//   Window *window = health_sleep_detail_card_create(health_data);
//   window_set_on_screen(window, true, true);
//   window_render(window, &s_ctx.gcontext);
// }

static Window *prv_create_card_and_render(HealthData *health_data) {
  Window *window = (Window *)health_sleep_detail_card_create(health_data);
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
  return window;
}

// Tests
//////////////////////

PBL_TEST(health_sleep_detail_card, render_no_data) {
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_detail_card, render_sleep_session) {
  HealthData health_data = {
    .sleep_start = (23 * PBL_SEC_PER_HOUR) + (3 * PBL_SEC_PER_MIN),
    .sleep_end = (7 * PBL_SEC_PER_HOUR) + (45 * PBL_SEC_PER_MIN),
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_detail_card, render_sleep_session_same_start_end_time) {
  HealthData health_data = {
    .sleep_start = (16 * PBL_SEC_PER_HOUR),
    .sleep_end = (16 * PBL_SEC_PER_HOUR),
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_detail_card, render_30_day_avg) {
  HealthData health_data = {
    .monthly_sleep_average = (8 * PBL_SEC_PER_HOUR) + (17 * PBL_SEC_PER_MIN),
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_detail_card, render_deep_sleep) {
  HealthData health_data = {
    .deep_sleep = (3 * PBL_SEC_PER_HOUR) + (23 * PBL_SEC_PER_MIN),
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_detail_card, render_sleep_data_1) {
  HealthData health_data = {
    .sleep_data[0] = (7 * PBL_SEC_PER_HOUR) + (11 * PBL_SEC_PER_MIN),
    .sleep_data[1] = (6 * PBL_SEC_PER_HOUR) + (52 * PBL_SEC_PER_MIN),
    .sleep_data[2] = (7 * PBL_SEC_PER_HOUR) + (13 * PBL_SEC_PER_MIN),
    .sleep_data[3] = (9 * PBL_SEC_PER_HOUR) + (21 * PBL_SEC_PER_MIN),
    .sleep_data[4] = (9 * PBL_SEC_PER_HOUR) + (18 * PBL_SEC_PER_MIN),
    .monthly_sleep_average = (8 * PBL_SEC_PER_HOUR) + (17 * PBL_SEC_PER_MIN),
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&health_data);

  // Page down once, as the down button would
  scroll_layer_set_content_offset(&card->scroll_layer, GPoint(0, -PBL_DISPLAY_HEIGHT), false);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_detail_card, render_sleep_data_2) {
  HealthData health_data = {
    .sleep_data[0] = (7 * PBL_SEC_PER_HOUR) + (14 * PBL_SEC_PER_MIN),
    .sleep_data[1] = (4 * PBL_SEC_PER_HOUR) + (59 * PBL_SEC_PER_MIN),
    .sleep_data[2] = (8 * PBL_SEC_PER_HOUR) + (17 * PBL_SEC_PER_MIN),
    .sleep_data[3] = (5 * PBL_SEC_PER_HOUR) + (34 * PBL_SEC_PER_MIN),
    .sleep_data[4] = (7 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .sleep_data[5] = (8 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .sleep_data[6] = (10 * PBL_SEC_PER_HOUR) + (11 * PBL_SEC_PER_MIN),
    .monthly_sleep_average = (8 * PBL_SEC_PER_HOUR) + (36 * PBL_SEC_PER_MIN),
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&health_data);

  GPoint offset = scroll_layer_get_content_offset(&card->scroll_layer);
  offset.y -= scroll_layer_get_content_size(&card->scroll_layer).h;

  scroll_layer_set_content_offset(&card->scroll_layer, offset, false);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

// Two sleep sessions with a spell awake between them, each with restful stretches
static void prv_add_night(HealthData *health_data) {
  const time_t fell_asleep = 1700000000;
  const struct {
    ActivitySessionType type;
    int start_min;
    int length_min;
  } sessions[] = {
    {ActivitySessionType_Sleep, 0, 247},         {ActivitySessionType_RestfulSleep, 37, 55},
    {ActivitySessionType_RestfulSleep, 167, 40}, {ActivitySessionType_Sleep, 259, 263},
    {ActivitySessionType_RestfulSleep, 307, 45}, {ActivitySessionType_RestfulSleep, 417, 20},
  };
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(sessions); i++) {
    health_data->activity_sessions[i] = (ActivitySession){
      .type = sessions[i].type,
      .start_utc = fell_asleep + (sessions[i].start_min * PBL_SEC_PER_MIN),
      .length_min = sessions[i].length_min,
    };
  }
  health_data->num_activity_sessions = PBL_ARRAY_SIZE(sessions);
}

PBL_TEST(health_sleep_detail_card, render_sleep_stages) {
  HealthData health_data = {
    .sleep_data[0] = (7 * PBL_SEC_PER_HOUR) + (55 * PBL_SEC_PER_MIN),
    .deep_sleep = (2 * PBL_SEC_PER_HOUR) + (40 * PBL_SEC_PER_MIN),
    .sleep_start = (23 * PBL_SEC_PER_HOUR) + (3 * PBL_SEC_PER_MIN),
    .sleep_end = (7 * PBL_SEC_PER_HOUR) + (45 * PBL_SEC_PER_MIN),
    .monthly_sleep_average = (8 * PBL_SEC_PER_HOUR) + (17 * PBL_SEC_PER_MIN),
  };
  prv_add_night(&health_data);

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

// Black-and-white screens are drawn light and inverted as a whole
PBL_TEST(health_sleep_detail_card, bw_dark_mode) {
#if PBL_BW
  system_theme_set_dark_mode(true);
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
  system_theme_set_dark_mode(false);
#endif
}
