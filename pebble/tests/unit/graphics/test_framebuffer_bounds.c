/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/window_private.h>

// Helper Functions
////////////////////////////////////
#include "8bit/test_framebuffer.h"
#include "test_graphics.h"

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"

static FrameBuffer *fb = nullptr;

#define COLOR(x)   ((GColor){.argb = GColor##x##ARGB8})
#define NUM_COLORS 4
GColor color_table[NUM_COLORS] = {
  COLOR(Red),
  COLOR(Yellow),
  COLOR(Cyan),
  COLOR(Black),
};

// Setup
PBL_TEST_SETUP(framebuffer_bounds) {
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
}

// Teardown
PBL_TEST_TEARDOWN(framebuffer_bounds) {
  free(fb);
}

// Tests
////////////////////////////////////

PBL_TEST(framebuffer_bounds, draw_within_framebuffer) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // This test should only be running on color displays
  pbl_test_assert(ctx.dest_bitmap.info.format == GBitmapFormat8Bit ||
                  ctx.dest_bitmap.info.format == GBitmapFormat8BitCircular);

  // This should touch all valid bytes in the framebuffer
  for (int y = PBL_DISPLAY_HEIGHT - 1; y >= 0; y--) {
    GColor color = color_table[y % NUM_COLORS];
    GBitmapDataRowInfo row_info = gbitmap_get_data_row_info(&ctx.dest_bitmap, y);
    for (int x = row_info.min_x; x < row_info.max_x; x++) {
      // Use direct framebuffer access to prove framebuffer-correct positioning
      row_info.data[x] = color.argb;
    }
  }
}
