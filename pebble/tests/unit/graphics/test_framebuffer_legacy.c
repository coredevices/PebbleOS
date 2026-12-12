/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>

// Helper Functions
////////////////////////////////////
#include "8bit/test_framebuffer.h"
#include "test_graphics.h"

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"

// The legacy 3.x framebuffer must be byte-for-byte identical to the chalk
// (spalding) packed circular layout, so chalk apps that access the
// framebuffer directly render correctly.

#define CHALK_GUARD_PAD         76
#define CHALK_FRAMEBUFFER_BYTES 25944

static FrameBuffer *fb = nullptr;

PBL_TEST_SETUP(framebuffer_legacy) {
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){LEGACY_3X_DISP_COLS, LEGACY_3X_DISP_ROWS});
}

PBL_TEST_TEARDOWN(framebuffer_legacy) {
  free(fb);
}

PBL_TEST(framebuffer_legacy, chalk_packed_layout) {
  const GBitmapDataRowInfoInternal *infos = g_gbitmap_legacy_3x_data_row_infos;

  // Spot-check rows against the original chalk table
  pbl_test_assert_eq(infos[0].offset, 0);
  pbl_test_assert_eq(infos[0].min_x, 76);
  pbl_test_assert_eq(infos[0].max_x, 103);
  pbl_test_assert_eq(infos[1].offset, 33);
  pbl_test_assert_eq(infos[1].min_x, 71);
  pbl_test_assert_eq(infos[1].max_x, 108);
  pbl_test_assert_eq(infos[90].min_x, 0);
  pbl_test_assert_eq(infos[90].max_x, 179);
  pbl_test_assert_eq(infos[179].offset, 25764);
  pbl_test_assert_eq(infos[179].min_x, 76);
  pbl_test_assert_eq(infos[179].max_x, 103);

  // First visible byte sits after the leading guard pad
  pbl_test_assert_eq(infos[0].offset + infos[0].min_x, CHALK_GUARD_PAD);

  size_t next = infos[0].offset + infos[0].min_x;
  for (int y = 0; y < LEGACY_3X_DISP_ROWS; y++) {
    // Circular mask is symmetric vertically and horizontally
    pbl_test_assert_eq(infos[y].min_x, infos[LEGACY_3X_DISP_ROWS - 1 - y].min_x);
    pbl_test_assert_eq(infos[y].max_x, LEGACY_3X_DISP_COLS - 1 - infos[y].min_x);
    // Visible pixels of each row are packed back-to-back
    pbl_test_assert_eq(infos[y].offset + infos[y].min_x, next);
    next += infos[y].max_x - infos[y].min_x + 1;
  }

  // 25792 visible bytes plus guard pads on both ends
  pbl_test_assert_eq(next + CHALK_GUARD_PAD, CHALK_FRAMEBUFFER_BYTES);
}

PBL_TEST(framebuffer_legacy, bitmap_uses_legacy_row_infos) {
  GBitmap bitmap = framebuffer_get_as_bitmap(fb, &fb->size);

  pbl_test_assert(bitmap.info.format == GBitmapFormat8BitCircular);
  pbl_test_assert(bitmap.data_row_infos == g_gbitmap_legacy_3x_data_row_infos);

  const GBitmapDataRowInfo row = gbitmap_get_data_row_info(&bitmap, 0);
  pbl_test_assert_eq(row.min_x, 76);
  pbl_test_assert_eq(row.max_x, 103);
  pbl_test_assert(&row.data[row.min_x] == fb->buffer + CHALK_GUARD_PAD);
}
