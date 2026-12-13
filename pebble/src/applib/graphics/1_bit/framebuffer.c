/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/assert.h>

#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/gtypes.h>

volatile const int FrameBuffer_MaxX = PBL_DISPLAY_WIDTH;
volatile const int FrameBuffer_MaxY = PBL_DISPLAY_HEIGHT;
volatile const int FrameBuffer_BytesPerRow = FRAMEBUFFER_BYTES_PER_ROW;

uint32_t *framebuffer_get_line(FrameBuffer *f, uint8_t y) {
  PBL_ASSERTN(y < f->size.h);

  return f->buffer + (y * ((f->size.w / 32) + 1));
}

inline size_t framebuffer_get_size_bytes(FrameBuffer *f) {
  // TODO: Make FRAMEBUFFER_SIZE_BYTES a macro which takes the cols and rows if we ever want to
  // support different size framebuffers for watches which have native 1-bit framebuffers where the
  // size is not just COLS * ROWS.
  return FRAMEBUFFER_SIZE_BYTES;
}
