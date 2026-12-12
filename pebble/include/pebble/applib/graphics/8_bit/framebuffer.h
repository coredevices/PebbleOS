/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

#include <pebble/applib/graphics/gtypes.h>

#define FRAMEBUFFER_BYTES_PER_ROW PBL_DISPLAY_WIDTH
#define FRAMEBUFFER_SIZE_BYTES    DISPLAY_FRAMEBUFFER_BYTES

#ifndef UNITTEST
typedef struct FrameBuffer {
  //! Word aligned so that rows can be compared and copied a word at a time
  uint8_t buffer[FRAMEBUFFER_SIZE_BYTES] PBL_ALIGNED(4);
  GSize size;       //<! Active size of the framebuffer
  GRect dirty_rect; //<! Smallest rect covering all dirty pixels.
  bool is_dirty;
} FrameBuffer;
#else // UNITTEST
// For unit-tests, the framebuffer buffer is moved to the end of the struct
// with no tail padding to allow for AddressSanitizer to catch memory overflows
typedef struct FrameBuffer {
  bool is_dirty;
  GSize size;       //<! Active size of the framebuffer
  GRect dirty_rect; //<! Smallest rect covering all dirty pixels.
  uint8_t buffer[FRAMEBUFFER_SIZE_BYTES];
} FrameBuffer;
static_assert(sizeof(FrameBuffer) == offsetof(FrameBuffer, buffer) + FRAMEBUFFER_SIZE_BYTES,
              "FrameBuffer must not have tail padding");
#endif

#if PBL_ROUND
//! Rows of the packed framebuffer of legacy round apps.
extern const GBitmapDataRowInfoInternal g_gbitmap_legacy_3x_data_row_infos[];
#endif

uint8_t *framebuffer_get_line(FrameBuffer *f, uint16_t y);
