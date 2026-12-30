/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pfs.h"
#include "test_health_app_includes.h"

#include <apps/normal/system/health/activity_detail_card.h>
#include <apps/normal/system/health/activity_summary_card.h>
#include <apps/normal/system/health/card_view.h>
#include <apps/normal/system/health/data.h>
#include <apps/normal/system/health/detail_card.h>
#include <apps/normal/system/health/hr_summary_card.h>
#include <apps/normal/system/health/sleep_detail_card.h>
#include <apps/normal/system/health/sleep_summary_card.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/shell/system_theme.h>

// Fakes
////////////////////////////////////

void clock_get_until_time_without_fulltime(char *buffer, int buf_size, time_t timestamp,
                                           int max_relative_hrs) {
  snprintf(buffer, buf_size, "5 MIN AGO");
}

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(health_card_view) {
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

PBL_TEST_TEARDOWN(health_card_view) {
}

// Helpers
//////////////////////

static Window *prv_create_card_and_render(HealthData *health_data) {
  Window *window = (Window *)health_card_view_create(health_data);
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
  return window;
}

// Tests
//////////////////////

PBL_TEST(health_card_view, render_indicators) {
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

// Black-and-white screens are drawn light and inverted as a whole
PBL_TEST(health_card_view, bw_dark_mode) {
#if PBL_BW
  system_theme_set_dark_mode(true);
  prv_create_card_and_render(&(HealthData){});
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
  system_theme_set_dark_mode(false);
#endif
}
