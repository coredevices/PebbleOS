/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <string.h>

#include <pbl/drivers/display.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/applib/graphics/gbitmap_pbi.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/draw/alloc.h>

uint8_t gbitmap_get_bits_per_pixel(GBitmapFormat format) {
  switch (format) {
    case GBitmapFormat1Bit:
    case GBitmapFormat1BitPalette:
      return 1;
    case GBitmapFormat2BitPalette:
      return 2;
    case GBitmapFormat4BitPalette:
      return 4;
    case GBitmapFormat8Bit:
    case GBitmapFormat8BitCircular:
      return 8;
  }
  return 0;
}

//! @return the size in bytes of the palette for a given format
uint8_t gbitmap_get_palette_size(GBitmapFormat format) {
  switch (format) {
    case GBitmapFormat1Bit:
    case GBitmapFormat8Bit:
    case GBitmapFormat8BitCircular:
      return 0;
    default:
      return (1 << gbitmap_get_bits_per_pixel(format));
  }
  return 0;
}

uint16_t gbitmap_format_get_row_size_bytes(int16_t width, GBitmapFormat format) {
  switch (format) {
    case GBitmapFormat1Bit:
      return PBL_DIV_ROUND_UP(width, 32) * 4; // word aligned bytes
    case GBitmapFormat8Bit:
      return width;
    case GBitmapFormat1BitPalette:
    case GBitmapFormat2BitPalette:
    case GBitmapFormat4BitPalette:
      return PBL_DIV_ROUND_UP(width * gbitmap_get_bits_per_pixel(format), 8); // byte aligned
    case GBitmapFormat8BitCircular:
      return 0; // variable width
  }
  return 0;
}

// indirection to allow conditional mocking in unit-tests
PBL_T_STATIC
#if !UNITTEST
// apparently, GCC doesn't inline this otherwise
// scary, I wonder how many more places like these aren't inlined
PBL_ALWAYS_INLINE
#endif
GBitmapDataRowInfo prv_gbitmap_get_data_row_info(const GBitmap *bitmap, uint16_t y) {
  if (bitmap->info.format == GBitmapFormat8BitCircular) {
#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT_CIRCULAR
    if (!bitmap->data_row_infos) {
      const uint16_t width = pbl_display_get_props(DISPLAY)->width;
      const uint16_t inset = pbl_display_round_inset(DISPLAY, y);
      return (GBitmapDataRowInfo){
        .data = (uint8_t *)bitmap->addr + y * width,
        .min_x = inset,
        .max_x = width - 1 - inset,
      };
    }
#endif
    const GBitmapDataRowInfoInternal *info = &bitmap->data_row_infos[y];
    return (GBitmapDataRowInfo){
      .data = (uint8_t *)bitmap->addr + info->offset,
      .min_x = info->min_x,
      .max_x = info->max_x,
    };
  } else {
    return (GBitmapDataRowInfo){
      .data = (uint8_t *)bitmap->addr + y * bitmap->row_size_bytes,
      .min_x = 0,
      // while this is conceptually wrong for .max_x as it should be
      // (.row_size_bytes / .bytes_per_pixel) - 1
      // it's still a valid value as we assume grect_get_max_x(.bounds) < .row_size_bytes * bpp
      // that way this is an efficient implementation of this functions contract
      .max_x = grect_get_max_x(&bitmap->bounds) - 1,
    };
  }
}

PBL_T_MOCKABLE GBitmapDataRowInfo gbitmap_get_data_row_info(const GBitmap *bitmap, uint16_t y) {
  return prv_gbitmap_get_data_row_info(bitmap, y);
}

void gbitmap_init_with_data(GBitmap *bitmap, const uint8_t *data) {
  BitmapData *bitmap_data = (BitmapData *)data;

  memset(bitmap, 0, sizeof(*bitmap));

  bitmap->row_size_bytes = bitmap_data->row_size_bytes;
  bitmap->info_flags = bitmap_data->info_flags;
  // Force this to false, just in case someone passes us some funny looking data.
  bitmap->info.is_bitmap_heap_allocated = false;

  // Note that our container contains values for the origin, but we want to ignore them.
  // This is because originally we just serialized GBitmap to disk,
  // but these fields don't really make sense for static images.
  // These origin fields are only used when reusing a byte buffer in a sub bitmap.
  // This allows us to have a shallow copy of a portion of a parent bitmap.
  // See gbitmap_init_as_sub_bitmap.
  bitmap->bounds.origin.x = 0; //((int16_t*)data)[2];
  bitmap->bounds.origin.y = 0; //((int16_t*)data)[3];

  bitmap->bounds.size.w = bitmap_data->width;
  bitmap->bounds.size.h = bitmap_data->height;

  // Bitmaps of version 0 have no format
  if (bitmap->info.version == GBITMAP_VERSION_0) {
    bitmap->info.format = GBitmapFormat1Bit;
  }

  if (gbitmap_get_palette_size(bitmap->info.format) > 0) {
    // Palette is positioned right after the pixel data
    bitmap->palette =
        (GColor *)(bitmap_data->data + (bitmap->row_size_bytes * bitmap->bounds.size.h));
    // Don't flag this as heap allocated, as it gets freed along with pixel data
    bitmap->info.is_palette_heap_allocated = false;
  }

  bitmap->addr = bitmap_data->data;

  bitmap->info.version = GBITMAP_VERSION_CURRENT;
}

void gbitmap_init_as_sub_bitmap(GBitmap *sub_bitmap, const GBitmap *base_bitmap, GRect sub_rect) {
  if (base_bitmap->info.version == GBITMAP_VERSION_0) {
    GBitmapLegacy2 *legacy_bitmap = (GBitmapLegacy2 *)sub_bitmap;
    *legacy_bitmap = *(GBitmapLegacy2 *)base_bitmap;
    // it's the responsibility of the parent bitmap to free the underlying data
    legacy_bitmap->is_heap_allocated = false;
  } else {
    *sub_bitmap = *base_bitmap;
    // it's the responsibility of the parent bitmap to free the underlying data and palette
    sub_bitmap->info.is_palette_heap_allocated = false;
    sub_bitmap->info.is_bitmap_heap_allocated = false;
  }
  grect_clip(&sub_rect, &base_bitmap->bounds);
  sub_bitmap->bounds = sub_rect;
}

static GColor *prv_allocate_palette(GBitmapFormat format) {
  GColor *palette = nullptr;
  uint8_t palette_size = gbitmap_get_palette_size(format);
  if (palette_size > 0) {
    palette = graphics_zalloc(palette_size * sizeof(GColor));
  }
  return palette;
}

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT_CIRCULAR
// Circular bitmaps cover the display
static bool prv_is_circular_full_screen(GSize size, GBitmapFormat format) {
  const struct pbl_display_props *props = pbl_display_get_props(DISPLAY);
  return format == GBitmapFormat8BitCircular && size.w == props->width && size.h == props->height;
}
#endif

PBL_T_STATIC size_t prv_gbitmap_size_for_data(GSize size, GBitmapFormat format) {
#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT_CIRCULAR
  if (prv_is_circular_full_screen(size, format)) {
    return size.w * size.h;
  }
#endif
  return gbitmap_format_get_row_size_bytes(size.w, format) * size.h;
}

bool gbitmap_alloc_data(GBitmap *bitmap, GSize size, GBitmapFormat format) {
  if (!bitmap) {
    return false;
  }

  bitmap->row_size_bytes = gbitmap_format_get_row_size_bytes(size.w, format);
  bitmap->bounds.size.w = size.w;
  bitmap->bounds.size.h = size.h;
  bitmap->info.version = GBITMAP_VERSION_CURRENT;
  bitmap->info.format = format;

  const size_t data_size = prv_gbitmap_size_for_data(size, format);
  bitmap->addr = graphics_zalloc(data_size);
  if (bitmap->addr) {
    bitmap->info.is_bitmap_heap_allocated = true;
    return true;
  }

  return false;
}

bool gbitmap_format_is_supported(GSize size, GBitmapFormat format) {
  switch (format) {
#if CONFIG_GRAPHICS_DRAW_FORMAT_1BIT
    case GBitmapFormat1Bit:
    case GBitmapFormat1BitPalette:
    case GBitmapFormat2BitPalette:
      return true;
#elif CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
    case GBitmapFormat1Bit:
    case GBitmapFormat8Bit:
    case GBitmapFormat1BitPalette:
    case GBitmapFormat2BitPalette:
    case GBitmapFormat4BitPalette:
      return true;
#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT_CIRCULAR
    case GBitmapFormat8BitCircular:
      return prv_is_circular_full_screen(size, format);
#endif
#endif
    default:
      return false;
  }
}

bool gbitmap_format_is_palettized(GBitmapFormat format) {
  return format >= GBitmapFormat1BitPalette && format <= GBitmapFormat4BitPalette;
}

bool gbitmap_alloc_palette(GBitmap *bitmap) {
  bitmap->palette = prv_allocate_palette(bitmap->info.format);
  if (!bitmap->palette) {
    return false;
  }
  bitmap->info.is_palette_heap_allocated = true;
  return true;
}

uint16_t gbitmap_get_bytes_per_row(const GBitmap *bitmap) {
  if (!bitmap) {
    return 0;
  }
  return bitmap->row_size_bytes;
}

GBitmapFormat gbitmap_get_format_raw(const GBitmap *bitmap) {
  if (!bitmap) {
    return GBitmapFormat1Bit;
  }
  return bitmap->info.format;
}

uint8_t *gbitmap_get_data(const GBitmap *bitmap) {
  if (!bitmap) {
    return nullptr;
  }
  return bitmap->addr;
}

void gbitmap_set_data(GBitmap *bitmap, uint8_t *data, GBitmapFormat format, uint16_t row_size_bytes,
                      bool free_on_destroy) {
  if (bitmap) {
    bitmap->addr = data;
    bitmap->info.format = format;
    bitmap->row_size_bytes = row_size_bytes;
    bitmap->info.is_bitmap_heap_allocated = free_on_destroy;
  }
}

GColor *gbitmap_get_palette(const GBitmap *bitmap) {
  if (!bitmap) {
    return nullptr;
  }
  return bitmap->palette;
}

void gbitmap_set_palette(GBitmap *bitmap, GColor *palette, bool free_on_destroy) {
  if (bitmap && palette) {
    if (bitmap->info.is_palette_heap_allocated) {
      graphics_free(bitmap->palette);
    }
    bitmap->palette = palette;
    bitmap->info.is_palette_heap_allocated = free_on_destroy;
  }
}

GRect gbitmap_get_bounds(const GBitmap *bitmap) {
  if (!bitmap) {
    return GRectZero;
  }
  return bitmap->bounds;
}

void gbitmap_set_bounds(GBitmap *bitmap, GRect bounds) {
  if (bitmap) {
    bitmap->bounds = bounds;
  }
}

void gbitmap_deinit(GBitmap *bitmap) {
  if (bitmap->info.is_bitmap_heap_allocated) {
    graphics_free(bitmap->addr);
  }
  bitmap->addr = nullptr;

  if (bitmap->info.is_palette_heap_allocated) {
    graphics_free(bitmap->palette);
  }
  bitmap->palette = nullptr;
}
