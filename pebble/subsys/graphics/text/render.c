/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/util/bitops.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/graphics/draw/gcontext.h>
#include <pebble/graphics/resource.h>
#include <pebble/graphics/state.h>
#include <pebble/graphics/text/context.h>
#include <pebble/graphics/text/render.h>
#include <pebble/graphics/text/resources.h>

#ifdef PEBBLE_FREEINK
#include "freeink.h"
#endif

typedef uint32_t GlyphBlock PBL_ALIGNED(1);

#if !defined(__clang__)
#pragma GCC optimize("O2")
#endif

static GRect get_glyph_rect(const GlyphData *glyph) {
  GRect r = {
    .size.w = glyph->header.width_px,
    .size.h = glyph->header.height_px,
    .origin.x = glyph->header.left_offset_px,
    .origin.y = glyph->header.top_offset_px
  };

  return r;
}

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
/// This function returns the x coordinate of where to write the contents of a given word (32-bits)
/// of data from the 1-bit frame buffer into the 8-bit framebuffer
/// @param dest_bitmap 8-bit destination frame buffer bitmap
/// @param block index of the 32-bit block in the 1-bit frame buffer being updated, from its start
/// @param y_offset row offset within the source 1-bit frame buffer
PBL_T_STATIC int32_t prv_convert_1bit_block_to_8bit_x(GBitmap *dest_bitmap, int32_t block,
                                                      int32_t y_offset) {
  // Each 32-bit block of the 1-bit frame buffer holds 32 pixels, so multiply by 32 to get the
  // offset within the destination 8-bit frame buffer. Also need to account for the fact that
  // the 1-bit frame buffer has unused bits at the end of each row, which the 8-bit frame buffer
  // has no padding for.
  const int32_t padding = (32 - (dest_bitmap->bounds.size.w % 32)) % 32;
  // Calculate the overall offset in the 8-bit bitmap
  const int32_t bitmap_offset_8bit = (block * 32) - (padding * y_offset);
  // Calculate just the offset from the start of the target row in the 8-bit bitmap (i.e. "x")
  return bitmap_offset_8bit - (dest_bitmap->bounds.size.w * y_offset);
}
#endif

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
#define COLOR_GLYPH_CHUNK_SIZE 64

typedef struct {
  const FontResource *font_res;
#ifdef PEBBLE_FREEINK
  const uint8_t *generated;
#endif
  uint32_t offset;
  uint32_t end;
  uint8_t pos;
  uint8_t len;
  uint8_t buf[COLOR_GLYPH_CHUNK_SIZE];
} ColorGlyphReader;

typedef struct {
  ColorGlyphReader reader;
  ColorGlyphMode mode;
  uint8_t bpp;
  uint8_t byte;
  uint8_t bits_left;
  uint8_t run_left;
  uint8_t run_value;
} ColorGlyphDecoder;

static bool prv_read(ColorGlyphReader *r, uint8_t *out, size_t len) {
#ifdef PEBBLE_FREEINK
  if (r->generated) {
    if (r->offset > CACHE_GLYPH_SIZE || len > CACHE_GLYPH_SIZE - r->offset)
      return false;
    memcpy(out, r->generated + r->offset, len);
    r->offset += len;
    return true;
  }
#endif
  const size_t n =
      graphics_resource_read(r->font_res->app_num, r->font_res->resource_id, r->offset, out, len);
  r->offset += len;
  return n == len;
}

static bool prv_read_byte(ColorGlyphReader *r, uint8_t *byte) {
  if (r->pos == r->len) {
    if (r->offset >= r->end) {
      return false;
    }
    r->len = PBL_MIN(sizeof(r->buf), r->end - r->offset);
    r->pos = 0;
    if (!prv_read(r, r->buf, r->len)) {
      return false;
    }
  }
  *byte = r->buf[r->pos++];
  return true;
}

static bool prv_decode_next(ColorGlyphDecoder *d, uint8_t *value) {
  if (d->mode == ColorGlyphModeRle) {
    if (d->run_left == 0) {
      uint8_t run;
      if (!prv_read_byte(&d->reader, &run)) {
        return false;
      }
      d->run_left = (run >> 4) + 1;
      d->run_value = run & 0x0F;
    }
    d->run_left--;
    *value = d->run_value;
    return true;
  }

  if (d->bits_left == 0) {
    if (!prv_read_byte(&d->reader, &d->byte)) {
      return false;
    }
    d->bits_left = 8;
  }
  d->bits_left -= d->bpp;
  *value = (d->byte >> d->bits_left) & ((1 << d->bpp) - 1);
  return true;
}

// Kept out of line so its decode buffers aren't on render_glyph's frame while the glyph loads,
// which the smallest stacks, of 2 KiB, can't afford
static PBL_NOINLINE void prv_render_color_glyph(GContext *ctx, const GlyphData *glyph,
                                                const GlyphLocation *location, const GRect *target,
                                                const GRect *clipped) {
  ColorGlyphDecoder d = {
    .reader = {
      .font_res = location->font_res,
      .offset = location->offset + sizeof(GlyphHeaderData)
    },
  };

#ifdef PEBBLE_FREEINK
  if (freeink__owns(location->font_res)) {
    d.reader.generated = (const uint8_t *)glyph->data;
    d.reader.offset = 0;
  }
#endif
  ColorGlyphHeader header;
  if (!prv_read(&d.reader, (uint8_t *)&header, sizeof(header)) ||
      header.palette_size > COLOR_GLYPH_MAX_PALETTE) {
    return;
  }
  d.mode = COLOR_GLYPH_MODE(header.encoding);
  d.bpp = COLOR_GLYPH_BPP(header.encoding);

  GColor palette[COLOR_GLYPH_MAX_PALETTE];
  if (d.mode == ColorGlyphModeTinted) {
    palette[0] = GColorClear;
    palette[1] = ctx->draw_state.text_color;
    if (ctx->draw_state.compositing_mode != GCompOpSet) {
      palette[1].a = 3;
    }
  } else if (!prv_read(&d.reader, (uint8_t *)palette, header.palette_size)) {
    return;
  }
  d.reader.end = d.reader.offset + header.data_len;

  GBitmap *dest_bitmap = graphics_context_get_bitmap(ctx);
  const bool direct = (d.mode != ColorGlyphModeTinted) && (d.bpp == 8);
  const uint8_t num_colors = (d.mode == ColorGlyphModeTinted) ? 2 : header.palette_size;
  const int16_t clip_max_x = grect_get_max_x(clipped);
  const int16_t clip_max_y = grect_get_max_y(clipped);

  for (int16_t y = 0; y < glyph->header.height_px; y++) {
    const int16_t dest_y = target->origin.y + y;
    if (dest_y >= clip_max_y) {
      break;
    }
    const bool row_visible = (dest_y >= clipped->origin.y);
    const GBitmapDataRowInfo row =
        row_visible ? gbitmap_get_data_row_info(dest_bitmap, dest_y) : (GBitmapDataRowInfo){};

    // Raw rows are byte-aligned
    d.bits_left = 0;

    for (int16_t x = 0; x < glyph->header.width_px; x++) {
      uint8_t value;
      if (!prv_decode_next(&d, &value)) {
        return;
      }

      const int16_t dest_x = target->origin.x + x;
      if (!row_visible || dest_x < clipped->origin.x || dest_x >= clip_max_x ||
          dest_x < row.min_x || dest_x > row.max_x) {
        continue;
      }

      GColor color;
      if (direct) {
        color.argb = value;
      } else if (value < num_colors) {
        color = palette[value];
      } else {
        continue;
      }

      uint8_t *pixel = &row.data[dest_x];
      if (color.a == 3) {
        *pixel = color.argb;
      } else if (color.a != 0) {
        *pixel = gcolor_alpha_blend(color, (GColor){.argb = *pixel}).argb;
      }
    }
  }
}
#endif

// PRO TIP: if you have to modify this function, expect to waste the rest of your day on it
void render_glyph(GContext *const ctx, const uint32_t codepoint, FontInfo *const font,
                  const GRect cursor) {
  if (codepoint_is_special(codepoint)) {
    TextRenderState *state = &graphics_get_state()->text_render;
    if (state->special_codepoint_handler_cb) {
      state->special_codepoint_handler_cb(ctx, codepoint, cursor,
                                          state->special_codepoint_handler_context);
    }
    return;
  }

  GlyphLocation location;
  const GlyphData *glyph = text_resources_get_glyph(&graphics_text_context_from(ctx)->font_cache,
                                                    codepoint, font, &location);

#ifdef PEBBLE_FREEINK
  if (!glyph)
    return;
#else
  PBL_ASSERTN(glyph);
#endif
  // Bitfiddle the metrics data:
  GRect glyph_metrics = get_glyph_rect(glyph);
  // Sit a substituted glyph on the primary font's baseline. Must happen before the target and
  // clipping rects are derived from it.
  glyph_metrics.origin.y += location.baseline_adjust;

  // Calculate the box that we intend to draw to the screen, in screen coordinates
  GRect glyph_target = {
    .origin =
        {.x = cursor.origin.x + glyph_metrics.origin.x,
         .y = cursor.origin.y + glyph_metrics.origin.y},
    .size = {.w = glyph_metrics.size.w, .h = glyph_metrics.size.h}
  };

  // The destination bitmap's x-coordinate and row advance. Used in the loop below.
  GBitmap *dest_bitmap = graphics_context_get_bitmap(ctx);
  const int32_t x = (int32_t)((int16_t)cursor.origin.x + (int16_t)glyph_metrics.origin.x);

  // Now clip that box against the screen/other UI elements. This rect will be the rect that we
  // actually fill with bits on the screen.
  GRect clipped_glyph_target = glyph_target;
  grect_clip(&clipped_glyph_target, &ctx->draw_state.clip_box);

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
  if (text_resources_glyph_is_color(&location)) {
    if (clipped_glyph_target.size.h > 0 && clipped_glyph_target.size.w > 0) {
      prv_render_color_glyph(ctx, glyph, &location, &glyph_target, &clipped_glyph_target);
      graphics_context_mark_dirty_rect(ctx, clipped_glyph_target);
    }
    return;
  }
#endif

  // The number of bits to be clipped off the edges
  const int left_clip = clipped_glyph_target.origin.x - glyph_target.origin.x;
  const int right_clip =
      PBL_MIN(glyph_target.size.w,
              PBL_MAX(0, glyph_target.size.w - clipped_glyph_target.size.w - left_clip));

#if !CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
  uint32_t *const base_addr = (uint32_t *)dest_bitmap->addr;
#endif

  // Destination blocks are indexes of 32-bit blocks from the start of the bitmap. For 8-bit,
  // they are of the 1-bit bitmap all calculations are made for, translated when drawing.
  const int32_t dest_block_x_begin =
      left_clip ? PBL_MAX(0, (PBL_DIV_ROUND_UP(x + left_clip, 32) - 1)) : (x / 32);

  if (clipped_glyph_target.size.h == 0 || clipped_glyph_target.size.w == 0) {
    return;
  }

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
  // NOTE: Since all calculations are based on 1-bit calculation - use the row size from
  // the 1-bit frame buffer
  const int row_size_bytes = 4 * PBL_DIV_ROUND_UP(dest_bitmap->bounds.size.w, 32);
#else
  const int row_size_bytes = dest_bitmap->row_size_bytes;
#endif // CONFIG_GRAPHICS_DRAW_FORMAT_8BIT

  // Number of blocks (i.e. 32-bit chunks)
  const int dest_row_length = row_size_bytes / 4;

  // The number of bits between the beginning of dest_block and glyph_block.
  // If x is negative we need to be fancy to get the rounded down remainder. This
  // is the number of bits to the right of the next 32-bit boundary to the left.
  // For example, if x is -5 we want this shift to be 27, since -32 (the nearest
  // boundary) + 27 = -5
  const uint8_t dest_shift_at_line_begin = (x >= 0) ? x % 32 : (x - ((x / 32) * 32));

  uint8_t dest_shift = dest_shift_at_line_begin;

  // The glyph bitmap starts the block after the metrics data:
  const GlyphBlock *glyph_block = glyph->data;

  // Set up the first piece of source glyph bitmap:
  int8_t glyph_block_bits_left = 32;
  uint32_t src = *glyph_block;

  // Use bit-rotate to align to shift the bitmap to align with the destination.
  // The advantage of rotate vs. bitwise shift is that we can use
  // the bits that wrapped around for the next dest_block
  src = pbl_rotl32(src, dest_shift);
  int8_t src_rotated = dest_shift;
  // how many 32-bit blocks do we need to bitblt on each row. If we're not word aligned we'll need
  // to modify an extra partial word, as we'll have an incomplete word on either side of the line
  // segment we're modifying. For 1-bit, each pixel goes into one bit in dest bitmap - so 32 pixels
  // per block
  const uint8_t num_dest_blocks_per_row =
      (clipped_glyph_target.size.w / 32) + (((dest_shift + left_clip) % 32) ? 1 : 0);

  // Handle clipping at the top of the character. We need to skip a number of bits in our source
  // data.
  const unsigned int bits_to_skip =
      glyph_metrics.size.w * (clipped_glyph_target.origin.y - glyph_target.origin.y);
  if (bits_to_skip) {
    glyph_block += bits_to_skip / 32;
    src = *glyph_block;

    // Simulate the rotate that happens at the bottom of the bitblt loop so our source value is set
    // up just as if we actually rendered those first few lines.
    src = pbl_rotl32(src, (dest_shift_at_line_begin +
                           ((0 - ((uint8_t)glyph_metrics.size.w)) % 32) *
                               (clipped_glyph_target.origin.y - glyph_target.origin.y)) %
                              32);
    src_rotated =
        (dest_shift_at_line_begin + ((0 - ((uint8_t)glyph_metrics.size.w)) % 32) *
                                        (clipped_glyph_target.origin.y - glyph_target.origin.y)) %
        32;
    glyph_block_bits_left -= bits_to_skip % 32;
  }

  for (int dest_y = clipped_glyph_target.origin.y;
       dest_y != clipped_glyph_target.origin.y + clipped_glyph_target.size.h; ++dest_y) {
    dest_shift = dest_shift_at_line_begin;

    // Number of bits to render on this line.
    uint8_t glyph_line_bits_left = clipped_glyph_target.size.w;

    int32_t dest_block = dest_block_x_begin + (dest_y * dest_row_length);
    const int32_t dest_block_end = dest_block + num_dest_blocks_per_row + 1;

    if (left_clip) {
      const int left_clip_shift = left_clip % 32;
      const int clipped_blocks = left_clip / 32;

      dest_shift = (dest_shift + left_clip_shift) % 32;
      glyph_block_bits_left -= left_clip_shift;

      glyph_block += clipped_blocks;

      if (glyph_block_bits_left <= 0) {
        src = *(++glyph_block);
        glyph_block_bits_left += 32;
        // Need to account for the dest_shift when loading up the new glyph block
        src = pbl_rotl32(src, glyph_block_bits_left + dest_shift);
        src_rotated = glyph_block_bits_left + dest_shift;
      }

      dest_block += clipped_blocks;
    }

    while (dest_block != dest_block_end && glyph_line_bits_left) {
      PBL_ASSERT(dest_block < dest_block_end, "DB=<%d> DBE=<%d>", (int)dest_block,
                 (int)dest_block_end);
      PBL_ASSERTN(dest_block >= 0);
      PBL_ASSERTN(dest_block <
                  row_size_bytes * (dest_bitmap->bounds.origin.y + dest_bitmap->bounds.size.h));

      // bitblt part of glyph_block:
      const uint8_t number_of_bits =
          PBL_MIN(32 - dest_shift, PBL_MIN(glyph_line_bits_left, glyph_block_bits_left));
      // number_of_bits may be 32: shifting a 32-bit 1 that far is undefined.
      const uint32_t mask = (uint32_t)((((uint64_t)1 << number_of_bits) - 1) << dest_shift);

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
      // dest_block is the block if the dest image was a 1-bit buffer
      // translate this to an x coordinate in the 8-bit buffer
      const int32_t block_start_x =
          prv_convert_1bit_block_to_8bit_x(dest_bitmap, dest_block, dest_y);
      const GBitmapDataRowInfo data_row = gbitmap_get_data_row_info(dest_bitmap, dest_y);
      // Only enter the loop if the current block is within the valid data row range
      if (block_start_x + 31 >= data_row.min_x && block_start_x <= data_row.max_x) {
        uint8_t *dest_addr = data_row.data + block_start_x;

        // For each bit in block, write that bit to the dest_bitmap
        for (unsigned int bitindex = 0; bitindex < 32; bitindex++) {
          const int32_t current_x = block_start_x + bitindex;
          // Stop iteration early if we have reached the end of the data row
          if (current_x > data_row.max_x) {
            break;
          }
          // Skip over pixels outside of the bitmap data's x coordinate range
          if (current_x < data_row.min_x) {
            continue;
          }
          // Find position in dest_bitmap that corresponds to the bit index
          // Write to that position if mask for that bit is 1
          if ((mask & src) & (1u << bitindex)) {
            GColor dest_color;
            if (ctx->draw_state.compositing_mode == GCompOpSet) {
              // Blend (i.e. for transparency) if GCompOpSet
              dest_color = gcolor_alpha_blend(ctx->draw_state.text_color,
                                              (GColor){.argb = dest_addr[bitindex]});
            } else {
              dest_color = ctx->draw_state.text_color;
              dest_color.a = 3;
            }
            dest_addr[bitindex] = dest_color.argb;
          }
        }
      }
#else
      if (gcolor_equal(ctx->draw_state.text_color, GColorBlack)) {
        base_addr[dest_block] &= ~(mask & src);
      } else {
        base_addr[dest_block] |= mask & src;
      }
#endif

      dest_shift = (dest_shift + number_of_bits) % 32;
      glyph_block_bits_left -= number_of_bits;
      glyph_line_bits_left -= number_of_bits;

      if (glyph_block_bits_left <= 0) {
        // We ran out of bits in the current glyph block. Get the next glyph blob:
        src = *(++glyph_block);
        glyph_block_bits_left += 32;
        src = pbl_rotl32(src, dest_shift);
        src_rotated = dest_shift;
        // Continue with this dest_block if there is still space left:
        if (dest_shift) {
          continue;
        }
      }

      ++dest_block;
    }

    dest_shift += right_clip % 32;

    // emulate having drawn the right clip
    if (glyph_block_bits_left <= right_clip) {
      int jump_words = (right_clip - glyph_block_bits_left) / 32 + 1;
      glyph_block += jump_words;
      src = *glyph_block;
      src = pbl_rotl32(src, src_rotated);
      glyph_block_bits_left += 32 * jump_words;
    }
    glyph_block_bits_left -= right_clip;

    // Rotate the bits into the right position for the next row:
    dest_shift = dest_shift_at_line_begin - dest_shift;
    src = pbl_rotl32(src, dest_shift % 32);
    src_rotated = (src_rotated + dest_shift) % 32;
  }

  graphics_context_mark_dirty_rect(ctx, clipped_glyph_target);
}
