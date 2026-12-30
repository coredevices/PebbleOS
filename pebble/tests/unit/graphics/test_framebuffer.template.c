/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/framebuffer.h>

#include <pbl/util/bitops.h>
#include <pbl/util/size.h>
#include <${BIT_DEPTH_NAME}/test_framebuffer.h>

#include <pbl_test.h>

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"

// Setup
////////////////////////////////////
static FrameBuffer framebuffer;

// Tests
////////////////////////////////////

PBL_TEST(framebuffer_${BIT_DEPTH_NAME}, framebuffer_clear) {
  // clear the framebuffer
  framebuffer_init(&framebuffer, &(GSize) { PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT });
  framebuffer_clear(&framebuffer);

  // check the clearing
#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 1
  for (int i = 0; i < PBL_ARRAY_SIZE(framebuffer.buffer); i++) {
    pbl_test_assert(framebuffer.buffer[i] == 0xffffffff);
  }
#elif CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
  for (int i = 0; i < PBL_ARRAY_SIZE(framebuffer.buffer); i++) {
    pbl_test_assert(framebuffer.buffer[i] == GColorWhite.argb);
  }
  GRect expected_dirty = GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  pbl_test_assert(!memcmp(&framebuffer.dirty_rect, &expected_dirty, sizeof(GRect)));
#else
  pbl_test_assert(false);
#endif

  pbl_test_assert(framebuffer.is_dirty == true);
}
