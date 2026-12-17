/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_health_app_includes.h"

#include <apps/normal/system/health/detail_card.h>
#include <apps/normal/system/health/progress.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>

#define BG_COLOR         PBL_IF_COLOR_ELSE(GColorBlueMoon, GColorWhite)
#define FILL_COLOR       PBL_IF_COLOR_ELSE(GColorKellyGreen, GColorDarkGray)
#define TODAY_FILL_COLOR PBL_IF_COLOR_ELSE(GColorMediumAquamarine, GColorDarkGray)

#define DEFAULT_ZONES                                                              \
  {                                                                                \
    {.label = "Today",                                                             \
     .value = "700",                                                               \
     .progress = 700,                                                              \
     .fill_color = TODAY_FILL_COLOR,                                               \
     .hide_typical = true},                                                        \
    {.label = "Wed", .value = "1100", .progress = 1100, .fill_color = FILL_COLOR}, \
    {.label = "Tue", .value = "400", .progress = 400, .fill_color = FILL_COLOR},   \
    {.label = "Mon", .value = "1300", .progress = 1300, .fill_color = FILL_COLOR}, \
    {.label = "Sun", .value = "800", .progress = 800, .fill_color = FILL_COLOR},   \
    {.label = "Sat", .value = "700", .progress = 700, .fill_color = FILL_COLOR},   \
    {.label = "Fri", .value = "1200", .progress = 1200, .fill_color = FILL_COLOR}, \
  }

static HealthDetailZone s_zones[] = DEFAULT_ZONES;

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(health_detail_card) {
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

PBL_TEST_TEARDOWN(health_detail_card) {
}

// Helpers
//////////////////////

static Window *prv_create_card_and_render(HealthDetailCardConfig *config) {
  Window *window = (Window *)health_detail_card_create(config);
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
  return window;
}

//! Pages down to the last page, as the down button would
static void prv_show_last_page(HealthDetailCard *card) {
  const int16_t content_h = scroll_layer_get_content_size(&card->scroll_layer).h;
  scroll_layer_set_content_offset(&card->scroll_layer, GPoint(0, PBL_DISPLAY_HEIGHT - content_h),
                                  false);
}

// Tests
//////////////////////

PBL_TEST(health_detail_card, render_no_data) {
  prv_create_card_and_render(&(HealthDetailCardConfig){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_one_heading) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .bg_color = BG_COLOR,
  };

  prv_create_card_and_render(&config);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_two_headings) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .secondary_label = "LABEL2",
          .secondary_value = "value2",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .bg_color = BG_COLOR,
  };

  prv_create_card_and_render(&config);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_subtitle_text) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .secondary_label = "LABEL2",
          .secondary_value = "value2",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .num_subtitles = 1,
    .subtitles =
        &(HealthDetailSubtitle){
          .label = "30 DAY AVG",
          .fill_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack),
        },
    .bg_color = BG_COLOR,
  };

  prv_create_card_and_render(&config);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_no_subtitle) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .bg_color = BG_COLOR,
    .daily_avg = 900,
    .weekly_max = 1300,
    .num_zones = PBL_ARRAY_SIZE(s_zones),
    .zones = s_zones,
  };

  prv_create_card_and_render(&config);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_zones) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .secondary_label = "LABEL2",
          .secondary_value = "value2",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .num_subtitles = 1,
    .subtitles =
        &(HealthDetailSubtitle){
          .label = "30 DAY AVG",
          .fill_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack),
        },
    .bg_color = BG_COLOR,
    .daily_avg = 900,
    .weekly_max = 1300,
    .num_zones = PBL_ARRAY_SIZE(s_zones),
    .zones = s_zones,
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&config);

  prv_show_last_page(card);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_bg_and_zone_colors) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .num_subtitles = 1,
    .subtitles =
        &(HealthDetailSubtitle){
          .label = "30 DAY AVG",
          .fill_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack),
        },
    .bg_color = BG_COLOR,
    .daily_avg = 900,
    .weekly_max = 1300,
    .num_zones = PBL_ARRAY_SIZE(s_zones),
    .zones = s_zones,
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&config);

  prv_show_last_page(card);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_crown) {
  HealthDetailZone zones[] = DEFAULT_ZONES;
  zones[1].show_crown = true;

  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .num_subtitles = 1,
    .subtitles =
        &(HealthDetailSubtitle){
          .label = "30 DAY AVG",
          .fill_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack),
        },
    .bg_color = BG_COLOR,
    .daily_avg = 900,
    .weekly_max = 1300,
    .num_zones = PBL_ARRAY_SIZE(zones),
    .zones = zones,
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&config);

  prv_show_last_page(card);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, render_zone_hide_typical) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .bg_color = BG_COLOR,
    .daily_avg = 900,
    .weekly_max = 1300,
    .num_zones = PBL_ARRAY_SIZE(s_zones),
    .zones = s_zones,
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&config);

  prv_show_last_page(card);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_detail_card, scroll_down) {
  HealthDetailCardConfig config = {
    .num_headings = 1,
    .headings =
        &(HealthDetailHeading){
          .primary_label = "LABEL1",
          .primary_value = "value1",
          .fill_color = GColorWhite,
#if PBL_BW
          .outline_color = GColorBlack,
#endif
        },
    .bg_color = BG_COLOR,
    .daily_avg = 900,
    .weekly_max = 1300,
    .num_zones = PBL_ARRAY_SIZE(s_zones),
    .zones = s_zones,
  };

  HealthDetailCard *card = (HealthDetailCard *)prv_create_card_and_render(&config);

  prv_show_last_page(card);

  window_render(&card->window, &s_ctx.gcontext);

  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
