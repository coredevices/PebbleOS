/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <applib/graphics/bitblt_private.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/8_bit/framebuffer.h>
#include <pebble/applib/graphics/bitblt.h>
#include <pebble/applib/graphics/graphics.h>

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"
#include "test_graphics.h"

#include <pbl/util/math.h>

// Setup
////////////////////////////////////
static GContext ctx;
static FrameBuffer framebuffer;
static uint8_t dest_bitmap_data[FRAMEBUFFER_SIZE_BYTES];
static GBitmap dest_bitmap = {
  .addr = dest_bitmap_data,
  .row_size_bytes = FRAMEBUFFER_BYTES_PER_ROW,
  .info.is_bitmap_heap_allocated = false,
  .info.format = GBitmapFormat8Bit,
  .info.version = GBITMAP_VERSION_CURRENT,
  .bounds = {
    .size = {.w = PBL_DISPLAY_WIDTH, .h = PBL_DISPLAY_HEIGHT},
    .origin = {0, 0},
  },
};

// Utilities
////////////////////////////////////
#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
extern GColor get_bitmap_color(GBitmap *bmp, int x, int y);
#endif

// @param color_index the color index (the value) to put into the bitmap at (x, y).
// @param bpp Bits per pixel.
// @para line_stride how many bytes per line in the bitmap data.
void packed_pixel_set(uint8_t *buf, uint8_t color_index, int16_t x, int16_t y, uint8_t bpp,
                      int16_t line_stride) {
  const uint8_t ppb = 8 / bpp;
  uint8_t idx = y * line_stride + (x / (ppb));
  const uint8_t shift = (8 - bpp) - bpp * (x % ppb);
  const uint8_t mask = ~(((1 << bpp) - 1) << shift);
  buf[idx] = buf[idx] & mask;
  buf[idx] |= ((color_index & ((1 << bpp) - 1)) << shift);
}

static bool prv_check_source_stripe_blit(const uint8_t *data, const GBitmap *src_bmp,
                                         GColor surround_color) {
  for (uint8_t y = 0; y < (FRAMEBUFFER_SIZE_BYTES / FRAMEBUFFER_BYTES_PER_ROW); ++y) {
    for (uint8_t x = 0; x < FRAMEBUFFER_BYTES_PER_ROW; ++x) {
      uint8_t color = data[y * FRAMEBUFFER_BYTES_PER_ROW + x];
      if (y < src_bmp->bounds.size.h && x < src_bmp->bounds.size.w) {
        if (color != src_bmp->palette[x].argb) {
          return false;
        }
      } else {
        if (color != surround_color.argb) {
          return false;
        }
      }
    }
  }
  return true;
}

// Tests
////////////////////////////////////

// setup and teardown
PBL_TEST_SETUP(bitblt_palette) {
  framebuffer_init(&framebuffer, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_graphics_context_init(&ctx, &framebuffer);
}

PBL_TEST_TEARDOWN(bitblt_palette) {
}

PBL_TEST(bitblt_palette, 1Bit_color) {
  const int BITS_PER_PIXEL = 1;
  const int PIXELS_PER_BYTE = (8 / BITS_PER_PIXEL);
  const int WIDTH = 2;
  const int HEIGHT = 2;
  const int ROW_STRIDE = PBL_DIV_ROUND_UP(WIDTH, PIXELS_PER_BYTE);

  uint8_t s_data[ROW_STRIDE * HEIGHT];
  GColor s_palette[1 << 1] = {GColorMelon, GColorIcterine};
  pbl_test_assert(sizeof(s_palette) == (1 << BITS_PER_PIXEL));
  GBitmap s_bmp = (GBitmap){
    .addr = s_data,
    .row_size_bytes = ROW_STRIDE,
    .info.format = GBitmapFormat1BitPalette,
    .info.version = GBITMAP_VERSION_CURRENT,
    .bounds = {.size = {WIDTH, HEIGHT}},
    .palette = s_palette,
  };
  memset(s_data, 0, sizeof(s_data));

  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      packed_pixel_set(s_data, x /* color_index */, x, y, BITS_PER_PIXEL, s_bmp.row_size_bytes);
    }
  }
  memset(dest_bitmap_data, GColorWhite.argb, sizeof(dest_bitmap_data));

#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
  char print_buf[20];
  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      snprintf(print_buf, sizeof(print_buf), "Failed index = %d, %d", x, y);
      pbl_test_check_msg(gcolor_equal(get_bitmap_color(&s_bmp, x, y), s_palette[x]), "%s",
                         print_buf);
      pbl_test_check_msg(gcolor_equal(get_bitmap_color(&s_bmp, x, y), s_palette[x]), "%s",
                         print_buf);
    }
  }
#endif
}

PBL_TEST(bitblt_palette, 4Bit_assign) {
  const int BITS_PER_PIXEL = 4;
  const int PIXELS_PER_BYTE = (8 / BITS_PER_PIXEL);
  const int WIDTH = 16;
  const int HEIGHT = 16;
  const int ROW_STRIDE = PBL_DIV_ROUND_UP(WIDTH, PIXELS_PER_BYTE);

  uint8_t s_data[ROW_STRIDE * HEIGHT];
  GColor s_palette[1 << 4] = {GColorMelon,        GColorIcterine,      GColorYellow,
                              GColorSunsetOrange, GColorScreaminGreen, GColorMagenta,
                              GColorOrange,       GColorFolly,         GColorLimerick,
                              GColorPictonBlue,   GColorPurple,        GColorCadetBlue,
                              GColorMalachite,    GColorGreen,         GColorIndigo,
                              GColorVividCerulean};
  pbl_test_assert(sizeof(s_palette) == (1 << BITS_PER_PIXEL));
  GBitmap s_bmp = (GBitmap){
    .addr = s_data,
    .row_size_bytes = ROW_STRIDE,
    .info.format = GBitmapFormat4BitPalette,
    .info.version = GBITMAP_VERSION_CURRENT,
    .bounds = {.size = {WIDTH, HEIGHT}},
    .palette = s_palette,
  };
  memset(s_data, 0, sizeof(s_data));

  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      packed_pixel_set(s_data, x /* color_index */, x, y, BITS_PER_PIXEL, s_bmp.row_size_bytes);
    }
  }
  memset(dest_bitmap_data, GColorWhite.argb, sizeof(dest_bitmap_data));

#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
  char print_buf[20];
  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      snprintf(print_buf, sizeof(print_buf), "Failed index = %d, %d", x, y);
      pbl_test_check_msg(gcolor_equal(get_bitmap_color(&s_bmp, x, y), s_palette[x]), "%s",
                         print_buf);
      pbl_test_check_msg(gcolor_equal(get_bitmap_color(&s_bmp, x, y), s_palette[x]), "%s",
                         print_buf);
    }
  }
#endif

  bitblt_bitmap_into_bitmap(&dest_bitmap, &s_bmp, GPointZero, GCompOpAssign, GColorWhite);

  pbl_test_assert(prv_check_source_stripe_blit(dest_bitmap_data, &s_bmp, GColorWhite));
}

static void prv_opaque_2bit_simple(GCompOp compositing_mode) {
  const int BITS_PER_PIXEL = 2;
  const int PIXELS_PER_BYTE = (8 / BITS_PER_PIXEL);
  const int WIDTH = 4;
  const int HEIGHT = 4;
  const int ROW_STRIDE = PBL_DIV_ROUND_UP(WIDTH, PIXELS_PER_BYTE);

  uint8_t s_data[ROW_STRIDE * HEIGHT];
  GColor s_palette[] = {GColorRed, GColorWhite, GColorBlack, GColorBlue};

  pbl_test_assert(sizeof(s_palette) == (1 << BITS_PER_PIXEL));

  GBitmap s_bmp = (GBitmap){
    .addr = s_data,
    .row_size_bytes = ROW_STRIDE,
    .info.format = GBitmapFormat2BitPalette,
    .info.version = GBITMAP_VERSION_CURRENT,
    .bounds = {.size = {WIDTH, HEIGHT}},
    .palette = s_palette,
  };

  memset(s_data, 0, sizeof(s_data));

  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      packed_pixel_set(s_data, x /* color_index */, x, y, BITS_PER_PIXEL, s_bmp.row_size_bytes);
    }
  }

  memset(dest_bitmap_data, GColorWhite.argb, sizeof(dest_bitmap_data));

#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
  char print_buf[20];
  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      snprintf(print_buf, sizeof(print_buf), "Failed index = %d, %d", x, y);
      pbl_test_check_msg(gcolor_equal(get_bitmap_color(&s_bmp, x, y), s_palette[x]), "%s",
                         print_buf);
      pbl_test_check_msg(gcolor_equal(get_bitmap_color(&s_bmp, x, y), s_palette[x]), "%s",
                         print_buf);
    }
  }
#endif

  bitblt_bitmap_into_bitmap(&dest_bitmap, &s_bmp, GPointZero, compositing_mode, GColorWhite);

  switch (compositing_mode) {
    case GCompOpTint: {
      // Since this is opaque, the tint_color will be used for the RGB value of the destination
      // image, so we want to use that as our palette.
      for (uint8_t idx = 0; idx < WIDTH; idx++) {
        if (s_palette[idx].a == 3) {
          s_palette[idx] = GColorWhite;
        }
      }
      break;
    }
    default:
      break;
  }

  pbl_test_assert(prv_check_source_stripe_blit(dest_bitmap_data, &s_bmp, GColorWhite));
}

static void prv_4bit_simple(GCompOp compositing_mode, GColor color, bool transparent) {
  const int BITS_PER_PIXEL = 4;
  const int PIXELS_PER_BYTE = (8 / BITS_PER_PIXEL);
  const int WIDTH = 16;
  const int HEIGHT = 16;
  const int ROW_STRIDE = PBL_DIV_ROUND_UP(WIDTH, PIXELS_PER_BYTE);

  uint8_t s_data[ROW_STRIDE * HEIGHT];
  GColor s_palette[] = {GColorMelon,         GColorIcterine,   GColorYellow, GColorSunsetOrange,
                        GColorScreaminGreen, GColorMagenta,    GColorOrange, GColorFolly,
                        GColorLimerick,      GColorPictonBlue, GColorPurple, GColorCadetBlue,
                        GColorMalachite,     GColorGreen,      GColorIndigo, GColorVividCerulean};

  pbl_test_assert(sizeof(s_palette) == (1 << BITS_PER_PIXEL));

  if (transparent) {
    // Make all of those colors fully transparent
    for (int i = 0; i < sizeof(s_palette); ++i) {
      s_palette[i].a = 0;
    }
  }

  GBitmap s_bmp = (GBitmap){
    .addr = s_data,
    .row_size_bytes = ROW_STRIDE,
    .info.format = GBitmapFormat4BitPalette,
    .info.version = GBITMAP_VERSION_CURRENT,
    .bounds = {.size = {WIDTH, HEIGHT}},
    .palette = s_palette,
  };

  memset(s_data, 0, sizeof(s_data));

  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      packed_pixel_set(s_data, x /* color_index */, x, y, BITS_PER_PIXEL, s_bmp.row_size_bytes);
    }
  }

  memset(dest_bitmap_data, GColorWhite.argb, sizeof(dest_bitmap_data));

  bitblt_bitmap_into_bitmap(&dest_bitmap, &s_bmp, GPointZero, compositing_mode, color);

  switch (compositing_mode) {
    case GCompOpSet: {
      if (transparent) {
        memset(s_palette, color.argb, sizeof(s_palette));
      }
      break;
    }
    case GCompOpAssign:
      break;
    case GCompOpTint: {
      for (uint8_t idx = 0; idx < WIDTH; idx++) {
        if (s_palette[idx].a == 3 || transparent) {
          s_palette[idx] = color;
        }
      }
      break;
    }
    default:
      break;
  }

  pbl_test_assert(prv_check_source_stripe_blit(dest_bitmap_data, &s_bmp, GColorWhite));
}

PBL_TEST(bitblt_palette, 2Bit_assign_opaque) {
  prv_opaque_2bit_simple(GCompOpAssign);
}

PBL_TEST(bitblt_palette, 2Bit_set_opaque) {
  prv_opaque_2bit_simple(GCompOpSet);
}

PBL_TEST(bitblt_palette, 2Bit_comptint_opaque) {
  prv_opaque_2bit_simple(GCompOpTint);
}

PBL_TEST(bitblt_palette, 4Bit_assign_opaque) {
  prv_4bit_simple(GCompOpAssign, GColorWhite, false /* opaque */);
}

PBL_TEST(bitblt_palette, 4Bit_assign_transparent) {
  prv_4bit_simple(GCompOpAssign, GColorWhite, true /* transparent */);
}

PBL_TEST(bitblt_palette, 4Bit_set_opaque) {
  prv_4bit_simple(GCompOpSet, GColorWhite, false /* opaque */);
}

PBL_TEST(bitblt_palette, 4Bit_set_transparent) {
  prv_4bit_simple(GCompOpSet, GColorWhite, true /* transparent */);
}

PBL_TEST(bitblt_palette, 4Bit_comptint_opaque) {
  prv_4bit_simple(GCompOpTint, GColorBlack, false /* opaque */);
  prv_4bit_simple(GCompOpTint, GColorBlue, false /* opaque */);
}

PBL_TEST(bitblt_palette, 4Bit_comptint_transparent) {
  prv_4bit_simple(GCompOpTint, GColorWhite, true /* transparent */);
}
