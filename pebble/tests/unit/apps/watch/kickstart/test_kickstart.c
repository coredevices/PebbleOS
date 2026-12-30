/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>

#include <apps/normal/watch/kickstart/kickstart.h>
#include <graphics/util.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/popups/timeline/peek.h>

extern void prv_window_load_handler(Window *window);
extern void prv_window_unload_handler(Window *window);
extern void prv_set_unobstructed_area_height(int16_t height);
extern void prv_set_data(KickstartData *data, int32_t current_steps, int32_t typical_steps,
                         int32_t daily_steps_avg, int32_t current_bpm);

// Fakes
/////////////////////

#include <fake_pbl_std.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

static bool s_clock_is_24h_style = false;
bool clock_is_24h_style(void) {
  return s_clock_is_24h_style;
}

// Stubs
/////////////////////

void tick_timer_service_subscribe(TimeUnits tick_units, TickHandler handler) {
}

void tick_timer_service_unsubscribe(void) {
}

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

static KickstartData s_data;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(kickstart) {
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

  // Reset data
  prv_set_data(&s_data, 0, 0, 0, 0);
  prv_set_unobstructed_area_height(0);
  s_clock_is_24h_style = false;

  // Init window
  window_init(&s_data.window, WINDOW_NAME("Kickstart"));
  window_set_user_data(&s_data.window, &s_data);
  window_set_window_handlers(&s_data.window, &(WindowHandlers){
                                               .load = prv_window_load_handler,
                                               .unload = prv_window_unload_handler,
                                             });
}

PBL_TEST_TEARDOWN(kickstart) {
  window_deinit(&s_data.window);
}

// Tests
//////////////////////

PBL_TEST(kickstart, render_no_data) {
  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(kickstart, render_obstructed_area) {
#if !PBL_ROUND
  prv_set_unobstructed_area_height(TIMELINE_PEEK_HEIGHT);
  prv_set_data(&s_data, 5543, 6500, 8000, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(kickstart, render_steps_above_typical) {
  prv_set_data(&s_data, 3528, 2500, 8000, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(kickstart, render_steps_below_typical) {
  prv_set_data(&s_data, 5543, 6500, 8000, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(kickstart, render_steps_above_daily_avg) {
  prv_set_data(&s_data, 10323, 7500, 8000, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(kickstart, render_hr_bpm) {
#ifdef CONFIG_PLATFORM_FLINT
  prv_set_data(&s_data, 10323, 7500, 13000, 82);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(kickstart, render_hr_bpm_obstructed) {
#ifdef CONFIG_PLATFORM_FLINT
  prv_set_data(&s_data, 10323, 7500, 13000, 82);
  prv_set_unobstructed_area_height(TIMELINE_PEEK_HEIGHT);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(kickstart, render_steps_above_daily_avg_24h) {
  s_clock_is_24h_style = true;
  prv_set_data(&s_data, 10323, 7500, 8000, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(kickstart, render_hr_bpm_24h) {
#ifdef CONFIG_PLATFORM_FLINT
  s_clock_is_24h_style = true;
  prv_set_data(&s_data, 10323, 7500, 13000, 82);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(kickstart, render_hr_bpm_obstructed_24h) {
#ifdef CONFIG_PLATFORM_FLINT
  s_clock_is_24h_style = true;
  prv_set_data(&s_data, 10323, 7500, 13000, 82);
  prv_set_unobstructed_area_height(TIMELINE_PEEK_HEIGHT);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

PBL_TEST(kickstart, render_PBL_43681) {
  prv_set_data(&s_data, 0, 1098, 8, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(kickstart, render_PBL_43717) {
  prv_set_data(&s_data, 7, 0, 7, 0);

  window_set_on_screen(&s_data.window, true, true);
  window_render(&s_data.window, &s_ctx.gcontext);
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}
