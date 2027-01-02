/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/graphics/draw/bitblt.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/compositor/compositor_private.h>
#include <pebble/services/compositor/default/compositor_slide_transitions.h>
#include <pebble/shell/system_theme.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static FrameBuffer s_app_fb;

FrameBuffer *compositor_get_framebuffer(void) {
  return fake_graphics_context_get_framebuffer();
}

GBitmap compositor_get_framebuffer_as_bitmap(void) {
  return framebuffer_get_as_bitmap(compositor_get_framebuffer(),
                                   &compositor_get_framebuffer()->size);
}

GBitmap compositor_get_app_framebuffer_as_bitmap(void) {
  return framebuffer_get_as_bitmap(&s_app_fb, &s_app_fb.size);
}

void compositor_scaled_app_fb_copy(const GRect update_rect, bool copy_relative_to_origin) {
  GBitmap dest = compositor_get_framebuffer_as_bitmap();
  GBitmap src = compositor_get_app_framebuffer_as_bitmap();
  bitblt_bitmap_into_bitmap(&dest, &src, update_rect.origin, GCompOpAssign, GColorWhite);
}

void compositor_scaled_app_fb_copy_offset(const GRect update_rect, bool copy_relative_to_origin,
                                          int16_t offset_y) {
}

// The row filler of compositor.c, for an app frame the size of the display
void compositor_app_framebuffer_fill_callback(GContext *ctx, int16_t y, Fixed_S16_3 x_range_begin,
                                              Fixed_S16_3 x_range_end, Fixed_S16_3 delta_begin,
                                              Fixed_S16_3 delta_end, void *user_data) {
  GBitmap dest = compositor_get_framebuffer_as_bitmap();
  GBitmap src = compositor_get_app_framebuffer_as_bitmap();
  const int16_t x = x_range_begin.integer;
  src.bounds = GRect(x, y, x_range_end.integer - x, 1);
  bitblt_bitmap_into_bitmap(&dest, &src, GPoint(x, y), GCompOpAssign, GColorWhite);
}

void clock_copy_time_string(char *buffer, uint8_t size) {
}

void compositor_render_modal(void) {
}

void compositor_set_modal_transition_offset(GPoint modal_offset) {
}

// Setup and Teardown
////////////////////////////////////

// Stripes standing for a screen's content, so a picture shows which pixels came from where
static void prv_draw_screen(GContext *ctx, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  for (int y = 0; y < PBL_DISPLAY_HEIGHT; y += 24) {
    graphics_fill_rect(ctx, &GRect(0, y, PBL_DISPLAY_WIDTH, 12));
  }
}

PBL_TEST_SETUP(compositor_slide_dark_transition) {
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();

  GContext *ctx = fake_graphics_context_get_context();
  // The incoming app's frame: draw it, then move it into the app framebuffer
  prv_draw_screen(ctx, PBL_IF_COLOR_ELSE(GColorBlue, GColorBlack));
  framebuffer_init(&s_app_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  memcpy(s_app_fb.buffer, compositor_get_framebuffer()->buffer, sizeof(s_app_fb.buffer));

  // The outgoing screen, which the transition draws over
  framebuffer_clear(compositor_get_framebuffer());
  prv_draw_screen(ctx, PBL_IF_COLOR_ELSE(GColorOrange, GColorBlack));
}

PBL_TEST_TEARDOWN(compositor_slide_dark_transition) {
}

// Helpers
////////////////////////////////////

static void prv_update(const CompositorTransition *transition, uint32_t progress) {
  Animation *animation = animation_create();
  transition->init(animation);
  transition->update(fake_graphics_context_get_context(), animation, progress);
}

static void prv_render(void) {
}

// Tests
////////////////////////////////////

// Round displays never slide into the timeline, they use the dot transition

PBL_TEST(compositor_slide_dark_transition, timeline_slide) {
  prv_update(compositor_slide_transition_timeline_get(
                 true /* is_future */, true /* is_destination */, false /* is_empty */),
             ANIMATION_NORMALIZED_MAX / 2);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(compositor_slide_dark_transition, timeline_slide_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_update(compositor_slide_transition_timeline_get(
                 true /* is_future */, true /* is_destination */, false /* is_empty */),
             ANIMATION_NORMALIZED_MAX / 2);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
