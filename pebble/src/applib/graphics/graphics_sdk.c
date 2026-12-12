/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/util/bitops.h>
#include <pbl/util/testing.h>

#include <pebble/applib/app_logging.h>
#include <pebble/applib/graphics/bitblt.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/graphics_bitmap.h>
#include <pebble/applib/graphics/graphics_context.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/graphics/text_resources.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_state/app_state/app_state.h>

static void prv_mark_framebuffer_dirty(void *data, const GRect *rect) {
  FrameBuffer *framebuffer = data;
  if (!framebuffer) {
    return;
  }
  if (rect) {
    framebuffer_mark_dirty_rect(framebuffer, *rect);
  } else {
    framebuffer_dirty_all(framebuffer);
  }
}

void graphics_context_init(GContext *context, FrameBuffer *framebuffer,
                           GContextInitializationMode init_mode) {
  PBL_ASSERTN(context);
  PBL_ASSERTN(framebuffer);

  *context = (GContext){
    // For apps, this is run before the app has a chance to run, so there's no concern here of the
    // app changing its framebuffer size.
    .dest_bitmap = framebuffer_get_as_bitmap(framebuffer, &framebuffer->size),
    .mark_dirty = prv_mark_framebuffer_dirty,
    .mark_dirty_data = framebuffer,
    .lock = false
  };

  graphics_context_set_default_drawing_state(context, init_mode);
#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
  if (process_manager_compiled_with_legacy2_sdk()) {
    context->draw_state.antialiased = false;
  }
#endif
}

void graphics_text_context_init(GTextContext *ctx, FrameBuffer *framebuffer,
                                GContextInitializationMode init_mode) {
  PBL_ASSERTN(ctx);
  *ctx = (GTextContext){};
  graphics_context_init(&ctx->gcontext, framebuffer, init_mode);
  text_resources_reset_cache(&ctx->font_cache);
}

FrameBuffer *graphics_context_get_framebuffer(GContext *ctx) {
  if (!ctx || ctx->mark_dirty != prv_mark_framebuffer_dirty) {
    return nullptr;
  }
  return ctx->mark_dirty_data;
}

void graphics_context_set_framebuffer(GContext *ctx, FrameBuffer *framebuffer) {
  PBL_ASSERTN(ctx);
  ctx->mark_dirty = prv_mark_framebuffer_dirty;
  ctx->mark_dirty_data = framebuffer;
}

GSize graphics_context_get_framebuffer_size(GContext *ctx) {
  FrameBuffer *framebuffer = graphics_context_get_framebuffer(ctx);
  if (framebuffer) {
    return framebuffer->size;
  }
  return GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
}

void graphics_draw_bitmap_in_rect_processed(GContext *ctx, const GBitmap *src_bitmap,
                                            const GRect *rect_ref, GBitmapProcessor *processor) {
  if (!ctx || ctx->lock || !rect_ref) {
    return;
  }
  GBitmap copy;
  graphics_draw_bitmap_in_rect_processed_internal(ctx, gbitmap_normalize(src_bitmap, &copy),
                                                  rect_ref, processor);
}

void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *src_bitmap, const GRect *rect_ref) {
  graphics_draw_bitmap_in_rect_processed(ctx, src_bitmap, rect_ref, nullptr);
}

void graphics_draw_bitmap_in_rect_by_value(GContext *ctx, const GBitmap *src_bitmap, GRect rect) {
  graphics_draw_bitmap_in_rect_processed(ctx, src_bitmap, &rect, nullptr);
}

void graphics_draw_rotated_bitmap(GContext *ctx, GBitmap *src, GPoint src_ic, int rotation,
                                  GPoint dest_ic) {
  GBitmap copy;
  graphics_draw_rotated_bitmap_internal(ctx, gbitmap_normalize(src, &copy), src_ic, rotation,
                                        dest_ic);
}

static void prv_graphics_convert_8_bit_to_1_bit(const GBitmap *from, GBitmap *to) {
  const GRect bounds = from->bounds;
  uint8_t *to_buffer = (uint8_t *)to->addr;

  const int y_start = bounds.origin.y;
  const int y_end = y_start + bounds.size.h;
  const int x_start = bounds.origin.x;
  const int x_end = x_start + bounds.size.w;

  for (int y = y_start; y < y_end; ++y) {
    int to_idx_base = y * to->row_size_bytes;
    uint8_t *line = to_buffer + to_idx_base;
    for (int x = x_start; x < x_end; ++x) {
      pbl_bitset8_clear(line, x);
    }
  }
}

GBitmap *graphics_capture_frame_buffer_format(GContext *ctx, GBitmapFormat format) {
  PBL_ASSERTN(ctx);
  if (ctx->lock) {
    APP_LOG(APP_LOG_LEVEL_WARNING,
            "Frame buffer has already been captured; it cannot be captured again until "
            "graphics_release_frame_buffer has been called.");
    return nullptr;
  }

  GBitmap *native = graphics_context_get_bitmap(ctx);

  if (format == native->info.format) {
    ctx->lock = true;
    return native;
  }

  GBitmap *result = nullptr;
  if (format == GBitmapFormat1Bit && native->info.format == GBitmapFormat8Bit) {
    if (process_manager_compiled_with_legacy2_sdk()) {
      result = app_state_legacy2_get_2bit_framebuffer();
    } else {
      result = gbitmap_create_blank(native->bounds.size, GBitmapFormat1Bit);
    }

    if (result) {
      prv_graphics_convert_8_bit_to_1_bit(native, result);
      ctx->lock = true;
    }
  }

  return result;
}

GBitmap *graphics_capture_frame_buffer_2bit(GContext *ctx) {
  return graphics_capture_frame_buffer_format(ctx, GBitmapFormat1Bit);
}

PBL_T_MOCKABLE GBitmap *graphics_capture_frame_buffer(GContext *ctx) {
  return graphics_capture_frame_buffer_native(ctx);
}

PBL_T_MOCKABLE bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  PBL_ASSERTN(ctx);
  if (gbitmap_get_format(buffer) != GBITMAP_NATIVE_FORMAT) {
    ctx->lock = false;
    bitblt_bitmap_into_bitmap(graphics_context_get_bitmap(ctx), buffer, GPointZero, GCompOpAssign,
                              GColorWhite);
    graphics_context_mark_dirty_all(ctx);

    // Don't destroy the bitmap we got from app_state_legacy2_get_2bit_framebuffer()
    if (!process_manager_compiled_with_legacy2_sdk()) {
      gbitmap_destroy(buffer);
    }
    return true;
  }

  return graphics_release_frame_buffer_native(ctx, buffer);
}
