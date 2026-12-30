/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>

#if !FAKE_GRAPHICS_CONTEXT_C
#include <graphics/util.h>
#endif

GContext *fake_graphics_context_get_context(void);

FrameBuffer *fake_graphics_context_get_framebuffer(void);

void fake_graphics_context_init(void);

#define FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP(name) \
  ({ pbl_test_check(gbitmap_pbi_eq(&fake_graphics_context_get_context()->dest_bitmap, name)); })

#define FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE()                                     \
  ({                                                                                       \
    pbl_test_check(                                                                        \
        gbitmap_pbi_eq(&fake_graphics_context_get_context()->dest_bitmap, TEST_PBI_FILE)); \
  })
