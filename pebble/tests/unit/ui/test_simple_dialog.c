/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/kernel/assert.h>
#include <pbl/util/hash.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/content_indicator.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/dialogs/simple_dialog.h>
#include <resource/resource_ids.auto.h>

static GTextContext s_ctx;

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>
#include <support/fixtures/screen_grid.h>

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

// Stubs
/////////////////////

#include <stubs_buffer.h>

AnimationProgress animation_timing_scaled(AnimationProgress time_normalized,
                                          AnimationProgress interval_start,
                                          AnimationProgress interval_end) {
  return interval_end;
}

KinoReel *kino_reel_scale_segmented_create(KinoReel *from_reel, bool take_ownership,
                                           GRect screen_frame) {
  return nullptr;
}

void kino_reel_scale_segmented_set_deflate_effect(KinoReel *reel, int16_t expand) {
}

bool kino_reel_scale_segmented_set_delay_by_distance(KinoReel *reel, GPoint target) {
  return false;
}

// Helper Functions
/////////////////////

#include "../graphics/test_graphics.h"
#include "../graphics/util.h"

// Setup and Teardown
////////////////////////////////////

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

PBL_TEST_SETUP(simple_dialog) {
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_gcontext_init(&s_ctx, fb);
  framebuffer_clear(fb);

  // Setup resources
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);

  resource_init();
}

PBL_TEST_TEARDOWN(simple_dialog) {
  system_theme_set_dark_mode(false);
  free(fb);

  gbitmap_destroy(s_dest_bitmap);
  s_dest_bitmap = nullptr;
}

// Helpers
//////////////////////

void prv_push_and_render_simple_dialog(Dialog *dialog) {
  gbitmap_destroy(s_dest_bitmap);

  const int16_t bitmap_width = PBL_DISPLAY_WIDTH;
  const int16_t bitmap_height = PBL_DISPLAY_HEIGHT;
  const GSize bitmap_size = GSize(bitmap_width, bitmap_height);
  s_dest_bitmap = gbitmap_create_blank(bitmap_size, CANVAS_GBITMAP_FORMAT);

  s_ctx.gcontext.dest_bitmap = *s_dest_bitmap;
  s_ctx.gcontext.draw_state.clip_box.size = bitmap_size;
  s_ctx.gcontext.draw_state.drawing_box.size = bitmap_size;

  // Fill the bitmap with pink (on color) or white (on b&w) so it's easier to see errors
  memset(s_dest_bitmap->addr, PBL_IF_COLOR_ELSE(GColorShockingPinkARGB8, GColorWhiteARGB8),
         s_dest_bitmap->row_size_bytes * s_dest_bitmap->bounds.size.h);

  window_set_on_screen(&dialog->window, true, true);
  window_render(&dialog->window, &s_ctx.gcontext);
}

// Tests
//////////////////////

static void prv_render_watchface_crashed(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Watchface crashed");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  dialog_set_text(dialog, "Watchface is not responding");
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_WARNING_LARGE);
  dialog_set_timeout(dialog, DIALOG_TIMEOUT_INFINITE /* no timeout */);

  prv_push_and_render_simple_dialog(dialog);
}

PBL_TEST(simple_dialog, watchface_crashed) {
  prv_render_watchface_crashed();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_battery_charged(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Battery Status");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  dialog_set_text(dialog, "Fully Charged");
  dialog_set_background_color(dialog, GColorKellyGreen);
  dialog_set_icon(dialog, RESOURCE_ID_BATTERY_ICON_FULL_LARGE);

  prv_push_and_render_simple_dialog(dialog);
}

PBL_TEST(simple_dialog, battery_charged) {
  prv_render_battery_charged();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_battery_warning(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Battery Status");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  uint32_t percent = 20;
  dialog_set_background_color(dialog, GColorRed);
  char buffer[25];
  snprintf(buffer, sizeof(buffer), "%d%% Battery", percent);
  dialog_set_text(dialog, buffer);
  dialog_set_icon(dialog, RESOURCE_ID_BATTERY_ICON_LOW_LARGE);

  prv_push_and_render_simple_dialog(dialog);
}

PBL_TEST(simple_dialog, battery_warning) {
  prv_render_battery_warning();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_ping(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Ping");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  dialog_set_background_color(dialog, GColorCobaltBlue);
  dialog_set_text_color(dialog, GColorWhite);
  dialog_set_text(dialog, "Ping");

  prv_push_and_render_simple_dialog(dialog);
}

PBL_TEST(simple_dialog, ping) {
  prv_render_ping();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_alarm_snooze(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Alarm Snooze");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  const char *snooze_text = "Snooze delay set to %d minutes";
  char snooze_buf[64];
  snprintf(snooze_buf, sizeof(snooze_buf), snooze_text, 10);
  dialog_set_text(dialog, snooze_buf);
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_CONFIRMATION_LARGE);
  dialog_set_background_color(dialog, GColorJaegerGreen);
  dialog_set_timeout(dialog, DIALOG_TIMEOUT_DEFAULT);

  prv_push_and_render_simple_dialog(dialog);
}

PBL_TEST(simple_dialog, alarm_snooze) {
  prv_render_alarm_snooze();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

static void prv_render_alarm_deleted(void) {
  SimpleDialog *simple_dialog = simple_dialog_create("Alarm Deleted");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  dialog_set_text(dialog, "Alarm Deleted");
  dialog_set_icon(dialog, RESOURCE_ID_RESULT_SHREDDED_LARGE);
  dialog_set_background_color(dialog, GColorJaegerGreen);
  dialog_set_timeout(dialog, DIALOG_TIMEOUT_DEFAULT);

  prv_push_and_render_simple_dialog(dialog);
}

PBL_TEST(simple_dialog, alarm_deleted) {
  prv_render_alarm_deleted();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

#if PBL_BW
PBL_TEST(simple_dialog, dark_battery_charged) {
  system_theme_set_dark_mode(true);
  prv_render_battery_charged();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(simple_dialog, dark_battery_warning) {
  system_theme_set_dark_mode(true);
  prv_render_battery_warning();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(simple_dialog, dark_ping) {
  system_theme_set_dark_mode(true);
  prv_render_ping();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(simple_dialog, dark_alarm_snooze) {
  system_theme_set_dark_mode(true);
  prv_render_alarm_snooze();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(simple_dialog, dark_alarm_deleted) {
  system_theme_set_dark_mode(true);
  prv_render_alarm_deleted();
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}
#endif

PBL_TEST(simple_dialog, content_sizes) {
  ScreenGrid grid;
  screen_grid_init(&grid, 1);
  for (PreferredContentSize size = grid.first_size; size <= grid.last_size; size++) {
    system_theme_set_content_size(size);
    SimpleDialog *simple_dialog = simple_dialog_create("Alarm Snooze");
    Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
    dialog_set_text(dialog, "Snooze delay set to 10 minutes");
    dialog_set_icon(dialog, RESOURCE_ID_GENERIC_CONFIRMATION_LARGE);
    dialog_set_background_color(dialog, GColorJaegerGreen);
    prv_push_and_render_simple_dialog(dialog);
    screen_grid_add(&grid, &s_ctx.gcontext, size, 0);
  }
  system_theme_set_content_size(PreferredContentSizeDefault);
  screen_grid_check(&grid, TEST_PBI_FILE);
}

PBL_TEST(simple_dialog, calendar_unmute) {
  SimpleDialog *simple_dialog = simple_dialog_create("Calendar Unmute");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  dialog_set_text(dialog, "Calendar Unmuted");
  dialog_set_icon(dialog, RESOURCE_ID_RESULT_MUTE_LARGE);
  dialog_set_timeout(dialog, DIALOG_TIMEOUT_DEFAULT);

  prv_push_and_render_simple_dialog(dialog);
  pbl_test_check(gbitmap_pbi_eq(s_dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(simple_dialog, does_text_fit) {
  const bool use_status_bar = true;
  const GSize icon_size = timeline_resources_get_gsize(TimelineResourceSizeLarge);

  char *msg = "1 line error";
  bool text_fits = simple_dialog_does_text_fit(msg, DISP_FRAME.size, icon_size, use_status_bar);
  pbl_test_assert(text_fits);

  msg = "This error fits on all of our displays";
  text_fits = simple_dialog_does_text_fit(msg, DISP_FRAME.size, icon_size, use_status_bar);
  pbl_test_assert(text_fits);

  msg = "This error is too long for rect displays";
  text_fits = simple_dialog_does_text_fit(msg, DISP_FRAME.size, icon_size, use_status_bar);
#if PBL_DISPLAY_WIDTH >= 200
  // The wider emery display still fits this string with the larger 28-point
  // font, just like the round gabbro display does.
  pbl_test_assert(text_fits);
#else
  pbl_test_assert(PBL_IF_RECT_ELSE(!text_fits, text_fits));
#endif

  msg = "This error is too long to fit on any display shape :(";
  text_fits = simple_dialog_does_text_fit(msg, DISP_FRAME.size, icon_size, use_status_bar);
  // With the larger 28-point font (and the round text-box inset that keeps it
  // wrapping to two lines), this string overflows the 2-line cap on every
  // display shape, living up to its name.
  pbl_test_assert(!text_fits);
}
