/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file framebuffer.c
//! Bitdepth independent routines for framebuffer.h
//! Bitdepth dependant routines can be found in the 1_bit & 8_bit folders in their
//! respective framebuffer.c files.

#include <string.h>

#include <pbl/kernel/assert.h>

#include <pebble/applib/graphics/framebuffer.h>

void framebuffer_init(FrameBuffer *fb, const GSize *size) {
  PBL_ASSERTN(!gsize_equal(size, &GSizeZero));
  fb->size = *size;
  framebuffer_reset_dirty(fb);
  // make sure the size is not bigger than the actual buffer size
  PBL_ASSERTN(framebuffer_get_size_bytes(fb) <= FRAMEBUFFER_SIZE_BYTES);
}

void framebuffer_clear(FrameBuffer *f) {
  PBL_ASSERTN(!gsize_equal(&f->size, &GSizeZero));
  memset(f->buffer, 0xff, framebuffer_get_size_bytes(f));
  framebuffer_dirty_all(f);
}

void framebuffer_mark_dirty_rect(FrameBuffer *f, GRect rect) {
  PBL_ASSERTN(!gsize_equal(&f->size, &GSizeZero));
  if (!f->is_dirty) {
    f->dirty_rect = rect;
  } else {
    f->dirty_rect = grect_union(&f->dirty_rect, &rect);
  }

  const GRect clip_rect = (GRect){GPointZero, f->size};
  grect_clip(&f->dirty_rect, &clip_rect);

  f->is_dirty = true;
}

GBitmap framebuffer_get_as_bitmap(FrameBuffer *fb, const GSize *size) {
  PBL_ASSERTN(!gsize_equal(size, &GSizeZero));
  const GBitmapDataRowInfoInternal *data_row_infos = nullptr;
#if PBL_ROUND
  if (size->w == LEGACY_3X_DISP_COLS && size->h == LEGACY_3X_DISP_ROWS) {
    data_row_infos = g_gbitmap_legacy_3x_data_row_infos;
  }
#endif

  return (GBitmap){
    .addr = fb->buffer,
    .row_size_bytes = gbitmap_format_get_row_size_bytes(size->w, GBITMAP_NATIVE_FORMAT),
    .info = (BitmapInfo){.format = GBITMAP_NATIVE_FORMAT, .version = GBITMAP_VERSION_CURRENT},
    .bounds = (GRect){GPointZero, *size},
    .data_row_infos = data_row_infos,
  };
}

void framebuffer_dirty_all(FrameBuffer *fb) {
  PBL_ASSERTN(!gsize_equal(&fb->size, &GSizeZero));
  fb->dirty_rect = (GRect){GPointZero, fb->size};
  fb->is_dirty = true;
}

void framebuffer_reset_dirty(FrameBuffer *fb) {
  PBL_ASSERTN(!gsize_equal(&fb->size, &GSizeZero));
  fb->dirty_rect = GRectZero;
  fb->is_dirty = false;
}

bool framebuffer_is_dirty(FrameBuffer *fb) {
  PBL_ASSERTN(!gsize_equal(&fb->size, &GSizeZero));
  return fb->is_dirty;
}

GSize framebuffer_get_size(FrameBuffer *fb) {
  return fb->size;
}
