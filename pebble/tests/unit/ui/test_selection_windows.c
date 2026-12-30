/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/time.h>
#include <pbl/util/hash.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <apps/normal/system/settings/content_size.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/date_time_selection_window_private.h>
#include <pebble/ui/time_range_selection_window.h>
#include <pebble/ui/time_selection_window.h>

// Helper Functions
/////////////////////

#include "../graphics/test_graphics.h"
#include "../graphics/util.h"

// Fakes
/////////////////////

#include "../../fixtures/load_test_resources.h"

#include <fake_graphics_context.h>
#include <fake_spi_flash.h>
#include <stubs_app_install_manager.h>

static GTextContext s_ctx;

void clock_get_time_tm(struct pbl_tm *time_tm) {
  time_t t = pbl_realtime();

  pbl_gmtime_r(&t, time_tm);
}

// End of year 9999 by default
static time_t s_max_settable_time;

time_t clock_get_max_settable_time(void) {
  return s_max_settable_time;
}

static bool s_clock_24h;

bool clock_is_24h_style(void) {
  return s_clock_24h;
}

static FrameBuffer *fb = nullptr;
static GBitmap *s_dest_bitmap;

// To easily render multiple windows in a single canvas, we'll use an 8-bit bitmap for color
// displays (including round), but we can use the native format for black and white displays (1-bit)
#define CANVAS_GBITMAP_FORMAT PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBITMAP_NATIVE_FORMAT)

// Overrides same function in graphics.c; we need to do this so we can pass in the GBitmapFormat
// we need to use for the unit test output canvas instead of relying on GBITMAP_NATIVE_FORMAT, which
// wouldn't work for Spalding since it uses GBitmapFormat8BitCircular
GBitmap *graphics_capture_frame_buffer(GContext *ctx) {
  PBL_ASSERTN(ctx);
  return graphics_capture_frame_buffer_format(ctx, CANVAS_GBITMAP_FORMAT);
}

// Overrides same function in graphics.c; we need to do this so we can release the framebuffer we're
// using even though its format doesn't match GBITMAP_NATIVE_FORMAT (see comment for mocked
// graphics_capture_frame_buffer() above)
bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  PBL_ASSERTN(ctx);
  ctx->lock = false;
  framebuffer_dirty_all(graphics_context_get_framebuffer(ctx));
  return true;
}

// The drawing code captures the frame buffer through these
GBitmap *graphics_capture_frame_buffer_native(GContext *ctx) {
  return graphics_capture_frame_buffer(ctx);
}

bool graphics_release_frame_buffer_native(GContext *ctx, GBitmap *buffer) {
  return graphics_release_frame_buffer(ctx, buffer);
}

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

// Stubs
/////////////////////

#include <stubs_buffer.h>

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(selection_windows) {
  s_clock_24h = false;
  s_max_settable_time = 253402300799LL;
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_gcontext_init(&s_ctx, fb);
  framebuffer_clear(fb);

  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(selection_windows) {
  free(fb);

  if (s_dest_bitmap) {
    gbitmap_destroy(s_dest_bitmap);
  }
  s_dest_bitmap = nullptr;
}

// Helpers
//////////////////////

#define GRID_CELL_PADDING 5

typedef void (*RenderCallback)(GContext *ctx, SettingsContentSize content_size);

static void prv_prepare_canvas_and_render_for_each_size(RenderCallback callback) {
  GContext *ctx = &s_ctx.gcontext;

  const unsigned int num_columns = SettingsContentSizeCount;

  const int16_t bitmap_width =
      (PBL_DISPLAY_WIDTH * num_columns) + (GRID_CELL_PADDING * (num_columns + 1));
  const int16_t bitmap_height = PBL_DISPLAY_HEIGHT;
  const GSize bitmap_size = GSize(bitmap_width, bitmap_height);
  s_dest_bitmap = gbitmap_create_blank(bitmap_size, CANVAS_GBITMAP_FORMAT);

  ctx->dest_bitmap = *s_dest_bitmap;
  ctx->draw_state.clip_box.size = bitmap_size;
  ctx->draw_state.drawing_box.size = bitmap_size;

  // Fill the bitmap with pink (on color) or white (on b&w) so it's easier to see errors
  memset(s_dest_bitmap->addr, PBL_IF_COLOR_ELSE(GColorShockingPinkARGB8, GColorWhiteARGB8),
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);

  for (SettingsContentSize content_size = 0; content_size < SettingsContentSizeCount;
       content_size++) {
    system_theme_set_content_size(settings_content_size_to_preferred_size(content_size));
    callback(ctx, content_size);
  }
}

void time_selection_window_set_to_current_time(TimeSelectionWindowData *date_time_window);

void time_selection_window_configure(TimeSelectionWindowData *time_selection_window,
                                     const TimeSelectionWindowConfig *config);

void time_selection_window_init(TimeSelectionWindowData *time_selection_window,
                                const TimeSelectionWindowConfig *config);

#define SELECTION_COLOR PBL_IF_COLOR_ELSE(GColorJaegerGreen, GColorBlack)

static const TimeSelectionWindowConfig s_time_config = {
  .label = "Time Config",
  .color = SELECTION_COLOR,
  .range = {
    .update = true,
    .text = "Range text yo!",
    .duration_m = 30,
    .enabled = true,
  },
};

static void prv_render_time_selection_window(GContext *ctx, SettingsContentSize content_size) {
  const int16_t x_offset =
      GRID_CELL_PADDING + (content_size * (GRID_CELL_PADDING + PBL_DISPLAY_WIDTH));
  ctx->draw_state.drawing_box.origin = GPoint(x_offset, 0);

  TimeSelectionWindowData selection_window;
  time_selection_window_init(&selection_window, &s_time_config);

  // 24h uses 06:20 to exercise the leading zero on the hour.
  selection_window.time_data.hour = s_clock_24h ? 6 : 16;
  selection_window.time_data.minute = 20;
  time_selection_window_configure(&selection_window, &s_time_config);

  // Set the window on screen so its window handlers will be called
  window_set_on_screen(&selection_window.window, true, true);

  window_render(&selection_window.window, ctx);
}

static void prv_render_time_range_selection_window(GContext *ctx,
                                                   SettingsContentSize content_size) {
  const int16_t x_offset =
      GRID_CELL_PADDING + (content_size * (GRID_CELL_PADDING + PBL_DISPLAY_WIDTH));
  ctx->draw_state.drawing_box.origin = GPoint(x_offset, 0);

  TimeRangeSelectionWindowData selection_window;
  time_range_selection_window_init(&selection_window, SELECTION_COLOR, nullptr, nullptr);

  selection_window.from.hour = s_clock_24h ? 6 : 16;
  selection_window.from.minute = 20;
  selection_window.to.hour = 18;
  selection_window.to.minute = 9;

  // Set the window on screen so its window handlers will be called
  window_set_on_screen(&selection_window.window, true, true);

  window_render(&selection_window.window, ctx);
}

// Tests
//////////////////////

PBL_TEST(selection_windows, time_selection_window) {
  prv_prepare_canvas_and_render_for_each_size(prv_render_time_selection_window);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(selection_windows, time_range_selection_window) {
  prv_prepare_canvas_and_render_for_each_size(prv_render_time_range_selection_window);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(selection_windows, time_selection_window_24h) {
  s_clock_24h = true;
  prv_prepare_canvas_and_render_for_each_size(prv_render_time_selection_window);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(selection_windows, time_range_selection_window_24h) {
  s_clock_24h = true;
  prv_prepare_canvas_and_render_for_each_size(prv_render_time_range_selection_window);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(selection_windows, date_year_up_to_max_settable_year) {
  // Past 2037, to 9999
  pbl_test_assert_eq(date_time_selection_step_year(2037 - 1900, 1), 2038 - 1900);
  pbl_test_assert_eq(date_time_selection_step_year(9999 - 1900, 1), 9999 - 1900);
  pbl_test_assert_eq(date_time_selection_step_year(2005 - 1900, 0), 2010 - 1900);

  // A calendar RTC, to 2099
  s_max_settable_time = 4102444799LL;
  pbl_test_assert_eq(date_time_selection_step_year(2098 - 1900, 1), 2099 - 1900);
  pbl_test_assert_eq(date_time_selection_step_year(2099 - 1900, 1), 2099 - 1900);
  pbl_test_assert_eq(date_time_selection_step_year(2150 - 1900, 0), 2099 - 1900);
}

PBL_TEST(selection_windows, date_leap_years) {
  // Years since 1900, months from 0
  pbl_test_assert_eq(date_time_selection_step_day(2024 - 1900, 1, 28, 1), 29);
  pbl_test_assert_eq(date_time_selection_step_day(2100 - 1900, 1, 28, 1), 1);
  pbl_test_assert_eq(date_time_selection_step_day(2300 - 1900, 1, 28, 1), 1);
  pbl_test_assert_eq(date_time_selection_step_day(2400 - 1900, 1, 28, 1), 29);
  pbl_test_assert_eq(date_time_selection_truncate_date(2100 - 1900, 1, 29), 28);
  pbl_test_assert_eq(date_time_selection_truncate_date(2300 - 1900, 1, 29), 28);
  pbl_test_assert_eq(date_time_selection_truncate_date(2400 - 1900, 1, 29), 29);
}
