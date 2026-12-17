/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_health_app_includes.h"

#include <pbl/util/units.h>

#include <apps/normal/system/health/data.h>
#include <apps/normal/system/health/sleep_summary_card.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/services/time.h>

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

const int s_now_utc = 1467763200; // July 6, 2016

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(health_sleep_summary_card) {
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

PBL_TEST_TEARDOWN(health_sleep_summary_card) {
}

// Helpers
//////////////////////

static void prv_create_card_and_render(HealthData *health_data) {
  Window window;
  window_init(&window, WINDOW_NAME("Health"));
  Layer *window_layer = window_get_root_layer(&window);
  Layer *card_layer = health_sleep_summary_card_create(health_data);
  layer_set_frame(card_layer, &window_layer->bounds);
  layer_add_child(window_layer, card_layer);
  window_set_background_color(&window, health_sleep_summary_card_get_bg_color(card_layer));
  window_set_on_screen(&window, true, true);
  window_render(&window, &s_ctx.gcontext);
}

// Tests
//////////////////////

PBL_TEST(health_sleep_summary_card, render_no_data) {
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_no_typical) {
  HealthData health_data = {
    .monthly_sleep_average = (9 * PBL_SEC_PER_HOUR),
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_no_sleep_last_night) {
  HealthData health_data = {
    // Used for text
    .typical_sleep = (10 * PBL_SEC_PER_HOUR),
    .monthly_sleep_average = (300 * PBL_SEC_PER_HOUR),

    // Used for typical
    .typical_sleep_start = -4 * PBL_SEC_PER_HOUR,
    .typical_sleep_end = 7 * PBL_SEC_PER_HOUR,
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_sleep_late_start_early_end1) {
  const time_t start_of_today = time_util_get_midnight_of(s_now_utc);

  HealthData health_data = {
    // Used for text
    .sleep_data[0] = (8 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .typical_sleep = (10 * PBL_SEC_PER_HOUR),
    .monthly_sleep_average = (300 * PBL_SEC_PER_HOUR),

    // Used for typical
    .sleep_start = -3 * PBL_SEC_PER_HOUR,
    .sleep_end = 5 * PBL_SEC_PER_HOUR,
    .typical_sleep_start = -4 * PBL_SEC_PER_HOUR,
    .typical_sleep_end = 7 * PBL_SEC_PER_HOUR,

    // The sleep ring are filled by sleep sessions
    .num_activity_sessions = 3,
    .activity_sessions[0] =
        {
          .start_utc = start_of_today - (3 * PBL_SEC_PER_HOUR), // 9pm
          .length_min = (3 * PBL_MIN_PER_HOUR),
          .type = ActivitySessionType_Sleep,
        },
    .activity_sessions[1] =
        {
          .start_utc = start_of_today + (1 * PBL_SEC_PER_HOUR), // 1am
          .length_min = (4 * PBL_MIN_PER_HOUR),
          .type = ActivitySessionType_Sleep,
        },
    .activity_sessions[2] = {
      .start_utc = start_of_today + (2 * PBL_SEC_PER_HOUR), // 2am
      .length_min = (1 * PBL_MIN_PER_HOUR) + 30,
      .type = ActivitySessionType_RestfulSleep,
    },
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_sleep_late_start_early_end2) {
  const time_t start_of_today = time_util_get_midnight_of(s_now_utc);

  HealthData health_data = {
    // Used for text
    .sleep_data[0] = (8 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .typical_sleep = (10 * PBL_SEC_PER_HOUR),
    .monthly_sleep_average = (300 * PBL_SEC_PER_HOUR),

    // Used for typical
    .sleep_start = 0 * PBL_SEC_PER_HOUR,
    .sleep_end = 7 * PBL_SEC_PER_HOUR,
    .typical_sleep_start = -1 * PBL_SEC_PER_HOUR,
    .typical_sleep_end = 8 * PBL_SEC_PER_HOUR,

    // The sleep ring are filled by sleep sessions
    .num_activity_sessions = 3,
    .activity_sessions[0] =
        {
          .start_utc = start_of_today - (0 * PBL_SEC_PER_HOUR), // 12am
          .length_min = (7 * PBL_MIN_PER_HOUR),
          .type = ActivitySessionType_Sleep,
        },
    .activity_sessions[1] =
        {
          .start_utc = start_of_today + (2 * PBL_SEC_PER_HOUR), // 2am
          .length_min = (1 * PBL_MIN_PER_HOUR) + 40,
          .type = ActivitySessionType_RestfulSleep,
        },
    .activity_sessions[2] = {
      .start_utc = start_of_today + (4 * PBL_SEC_PER_HOUR), // 4am
      .length_min = (2 * PBL_MIN_PER_HOUR),
      .type = ActivitySessionType_RestfulSleep,
    },
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_sleep_early_start_early_end1) {
  const time_t start_of_today = time_util_get_midnight_of(s_now_utc);

  HealthData health_data = {
    // Used for text
    .sleep_data[0] = (8 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .typical_sleep = (10 * PBL_SEC_PER_HOUR),
    .monthly_sleep_average = (300 * PBL_SEC_PER_HOUR),

    // Used for typical
    .sleep_start = -3 * PBL_SEC_PER_HOUR,
    .sleep_end = 7 * PBL_SEC_PER_HOUR,
    .typical_sleep_start = -1 * PBL_SEC_PER_HOUR,
    .typical_sleep_end = 8 * PBL_SEC_PER_HOUR,

    // The sleep ring are filled by sleep sessions
    .num_activity_sessions = 3,
    .activity_sessions[0] =
        {
          .start_utc = start_of_today - (3 * PBL_SEC_PER_HOUR), // 9pm
          .length_min = (10 * PBL_MIN_PER_HOUR),
          .type = ActivitySessionType_Sleep,
        },
    .activity_sessions[1] =
        {
          .start_utc = start_of_today - (2 * PBL_SEC_PER_HOUR), // 10pm
          .length_min = (1 * PBL_MIN_PER_HOUR),
          .type = ActivitySessionType_RestfulSleep,
        },
    .activity_sessions[2] = {
      .start_utc = start_of_today + (3 * PBL_SEC_PER_HOUR), // 3am
      .length_min = (1 * PBL_MIN_PER_HOUR) + 15,
      .type = ActivitySessionType_RestfulSleep,
    },
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_sleep_early_start_late_end1) {
  const time_t start_of_today = time_util_get_midnight_of(s_now_utc);

  HealthData health_data = {
    // Used for text
    .sleep_data[0] = (8 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .typical_sleep = (10 * PBL_SEC_PER_HOUR),
    .monthly_sleep_average = (300 * PBL_SEC_PER_HOUR),

    // Used for typical
    .sleep_start = -3 * PBL_SEC_PER_HOUR,
    .sleep_end = 7 * PBL_SEC_PER_HOUR,
    .typical_sleep_start = -4 * PBL_SEC_PER_HOUR,
    .typical_sleep_end = 5 * PBL_SEC_PER_HOUR,

    // The sleep ring are filled by sleep sessions
    .num_activity_sessions = 2,
    .activity_sessions[0] =
        {
          .start_utc = start_of_today - (3 * PBL_SEC_PER_HOUR),
          .length_min = (3 * PBL_MIN_PER_HOUR),
          .type = ActivitySessionType_Sleep,
        },
    .activity_sessions[1] = {
      .start_utc = start_of_today + (1 * PBL_SEC_PER_HOUR),
      .length_min = (6 * PBL_MIN_PER_HOUR),
      .type = ActivitySessionType_Sleep,
    },
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(health_sleep_summary_card, render_sleep_late_start_late_end1) {
  const time_t start_of_today = time_util_get_midnight_of(s_now_utc);

  HealthData health_data = {
    // Used for text
    .sleep_data[0] = (8 * PBL_SEC_PER_HOUR) + (12 * PBL_SEC_PER_MIN),
    .typical_sleep = (10 * PBL_SEC_PER_HOUR),
    .monthly_sleep_average = (300 * PBL_SEC_PER_HOUR),

    // Used for typical
    .sleep_start = -4 * PBL_SEC_PER_HOUR,
    .sleep_end = 4 * PBL_SEC_PER_HOUR,
    .typical_sleep_start = -3 * PBL_SEC_PER_HOUR,
    .typical_sleep_end = 3 * PBL_SEC_PER_HOUR,

    // The sleep ring are filled by sleep sessions
    .num_activity_sessions = 1,
    .activity_sessions[0] = {
      .start_utc = start_of_today - (4 * PBL_SEC_PER_HOUR),
      .length_min = (8 * PBL_MIN_PER_HOUR),
      .type = ActivitySessionType_Sleep,
    }
  };

  prv_create_card_and_render(&health_data);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
