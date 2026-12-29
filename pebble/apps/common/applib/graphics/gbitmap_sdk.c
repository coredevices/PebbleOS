/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "gbitmap_size.h"

#include <stddef.h>
#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/heap.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/applib/graphics/gbitmap_png.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/draw/gbitmap_pbi.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscalls.h>

static GBitmap *prv_allocate_gbitmap(void) {
  if (process_manager_compiled_with_legacy2_sdk()) {
    return (GBitmap *)applib_type_zalloc(GBitmapLegacy2);
  }
  return applib_type_zalloc(GBitmap);
}

static size_t prv_gbitmap_size(void) {
  if (process_manager_compiled_with_legacy2_sdk()) {
    return applib_type_size(GBitmapLegacy2);
  }
  return applib_type_size(GBitmap);
}

uint8_t gbitmap_get_version(const GBitmap *bitmap) {
  if (process_manager_compiled_with_legacy2_sdk()) {
    return GBITMAP_VERSION_0;
  }
  return bitmap->info.version;
}

static bool prv_gbitmap_is_context(const GBitmap *bitmap) {
  GContext *ctx = app_state_get_graphics_context();
  return ctx && (bitmap->addr == graphics_context_get_bitmap(ctx)->addr);
}

GBitmapFormat gbitmap_get_format(const GBitmap *bitmap) {
  if (!bitmap) {
    return GBitmapFormat1Bit;
  }

  if (process_manager_compiled_with_legacy2_sdk() ||
      gbitmap_get_version(bitmap) == GBITMAP_VERSION_0) {
    // If the bitmap is from the graphics context, return its format
    // otherwise return the Legacy2 default 1-Bit format
    // to support legacy applications that mis-set the format flags
    return (prv_gbitmap_is_context(bitmap)) ? bitmap->info.format : GBitmapFormat1Bit;
  }
  return bitmap->info.format;
}

const GBitmap *gbitmap_normalize(const GBitmap *bitmap, GBitmap *copy) {
  if (!bitmap) {
    return nullptr;
  }

  const bool legacy2 = process_manager_compiled_with_legacy2_sdk();
  if ((!legacy2 && bitmap->info.version != GBITMAP_VERSION_0) || prv_gbitmap_is_context(bitmap)) {
    return bitmap;
  }

  // Without a version, a bitmap is 1-bit; a 2.x app's one ends with its bounds
  *copy = (GBitmap){
    .addr = bitmap->addr,
    .row_size_bytes = bitmap->row_size_bytes,
    .info = {.format = GBitmapFormat1Bit, .version = GBITMAP_VERSION_CURRENT},
    .bounds = bitmap->bounds,
  };
  return copy;
}

BitmapInfo gbitmap_get_info(const GBitmap *bitmap) {
  if (!bitmap) {
    return (BitmapInfo){};
  }

  // In 2.x, GBitmap was exposed and info_flags was only used for keeping track of heap allocation.
  // Some apps were constructing their own GBitmaps, and not setting info_flags.
  // For a legacy2 app, zero out all info fields except for bitmap heap allocation, and assume
  // that if the flag is set and the bitmap is allocated on the heap, the flag is valid.
  if (process_manager_compiled_with_legacy2_sdk()) {
    struct pbl_heap *heap = app_state_get_heap();
    return (BitmapInfo){
      .is_bitmap_heap_allocated =
          bitmap->info.is_bitmap_heap_allocated && pbl_heap_is_allocated(heap, bitmap->addr),
    };
  }
  return bitmap->info;
}

// 2.x apps allocate GBitmapLegacy2, the start of GBitmap
static void prv_init_with_data(GBitmap *bitmap, const uint8_t *data) {
  if (!process_manager_compiled_with_legacy2_sdk()) {
    gbitmap_init_with_data(bitmap, data);
    return;
  }

  GBitmap full;
  gbitmap_init_with_data(&full, data);
  bitmap->addr = full.addr;
  bitmap->row_size_bytes = full.row_size_bytes;
  bitmap->info_flags = full.info_flags;
  bitmap->info.format = GBitmapFormat1Bit;
  bitmap->bounds = full.bounds;
}

GBitmap *gbitmap_create_with_data(const uint8_t *data) {
  GBitmap *bitmap = prv_allocate_gbitmap();
  if (bitmap) {
    prv_init_with_data(bitmap, data);
  }
  return bitmap;
}

GBitmap *gbitmap_create_as_sub_bitmap(const GBitmap *base_bitmap, GRect sub_rect) {
  GBitmap *bitmap = prv_allocate_gbitmap();
  if (!bitmap) {
    return nullptr;
  }

  if (process_manager_compiled_with_legacy2_sdk()) {
    GBitmapLegacy2 *legacy_bitmap = (GBitmapLegacy2 *)bitmap;
    *legacy_bitmap = *(const GBitmapLegacy2 *)base_bitmap;
    // it's the responsibility of the parent bitmap to free the underlying data
    legacy_bitmap->is_heap_allocated = false;
    grect_clip(&sub_rect, &base_bitmap->bounds);
    bitmap->bounds = sub_rect;
  } else {
    gbitmap_init_as_sub_bitmap(bitmap, base_bitmap, sub_rect);
  }
  return bitmap;
}

static GBitmap *prv_gbitmap_create_blank(GSize size, GBitmapFormat format) {
  GBitmap *bitmap = prv_allocate_gbitmap();
  if (bitmap && !gbitmap_alloc_data(bitmap, size, format)) {
    applib_free(bitmap);
    return nullptr;
  }
  return bitmap;
}

PBL_T_STATIC GBitmap *prv_gbitmap_create_blank_internal_no_platform_checks(GSize size,
                                                                           GBitmapFormat format) {
  GBitmap *bitmap = prv_gbitmap_create_blank(size, format);

  if (bitmap && gbitmap_format_is_palettized(format) && !gbitmap_alloc_palette(bitmap)) {
    gbitmap_destroy(bitmap);
    bitmap = nullptr;
  }

  return bitmap;
}

GBitmap *gbitmap_create_blank(GSize size, GBitmapFormat format) {
  if (process_manager_compiled_with_legacy2_sdk() && format != GBitmapFormat1Bit) {
    return nullptr;
  }

  if (!gbitmap_format_is_supported(size, format)) {
    return nullptr;
  }

  return prv_gbitmap_create_blank_internal_no_platform_checks(size, format);
}

GBitmapLegacy2 *gbitmap_create_blank_2bit(GSize size) {
  return (GBitmapLegacy2 *)gbitmap_create_blank(size, GBitmapFormat1Bit);
}

GBitmap *gbitmap_create_blank_with_palette(GSize size, GBitmapFormat format, GColor *palette,
                                           bool free_on_destroy) {
  PBL_ASSERTN(!process_manager_compiled_with_legacy2_sdk());

  if (!gbitmap_format_is_supported(size, format)) {
    return nullptr;
  }

  if (!gbitmap_format_is_palettized(format)) {
    return nullptr;
  }

  GBitmap *bitmap = prv_gbitmap_create_blank(size, format);
  if (bitmap) {
    gbitmap_set_palette(bitmap, palette, free_on_destroy);
  }

  return bitmap;
}

// Adapted from http://aggregate.org/MAGIC/#Bit%20Reversal
PBL_T_STATIC uint8_t prv_byte_reverse(uint8_t b) {
  b = (b & 0xaa) >> 1 | (b & 0x55) << 1;
  b = (b & 0xcc) >> 2 | (b & 0x33) << 2;
  b = (b & 0xf0) >> 4 | (b & 0x0f) << 4;
  return b;
}

GBitmap *gbitmap_create_palettized_from_1bit(const GBitmap *src_bitmap) {
  PBL_ASSERTN(!process_manager_compiled_with_legacy2_sdk());
  GBitmap *bitmap = nullptr;
  if (src_bitmap && gbitmap_get_format(src_bitmap) == GBitmapFormat1Bit) {
    // Allocate the full size of the image up until the end of the bounds.
    // This eliminates edge cases where the bounds may start within a byte,
    // and not enough space would be allocated. This allows us to do all copying
    // from { 0, 0 } and simplifies copy.
    GSize size = (GSize){
      .w = src_bitmap->bounds.size.w + src_bitmap->bounds.origin.x,
      .h = src_bitmap->bounds.size.h + src_bitmap->bounds.origin.y
    };
    bitmap = gbitmap_create_blank(size, GBitmapFormat1BitPalette);
    if (bitmap) {
      // Perform conversion
      uint8_t *src_data = (uint8_t *)src_bitmap->addr;
      uint8_t *dest_data = (uint8_t *)bitmap->addr;
      for (int y = 0; y < bitmap->bounds.size.h; ++y) {
        for (int b = 0; b < bitmap->row_size_bytes; ++b) {
          int dest_idx = y * bitmap->row_size_bytes + b;
          int src_idx = y * src_bitmap->row_size_bytes + b;
          dest_data[dest_idx] = prv_byte_reverse(src_data[src_idx]);
        }
      }
      bitmap->bounds = src_bitmap->bounds;
      bitmap->palette[0] = GColorBlack;
      bitmap->palette[1] = GColorWhite;
    }
  }
  return bitmap;
}

bool gbitmap_init_with_resource(GBitmap *bitmap, uint32_t resource_id) {
  ResAppNum app_resource_bank = sys_get_current_resource_num();
  return gbitmap_init_with_resource_system(bitmap, app_resource_bank, resource_id);
}

GBitmap *gbitmap_create_with_resource(uint32_t resource_id) {
  ResAppNum app_num = sys_get_current_resource_num();
  return gbitmap_create_with_resource_system(app_num, resource_id);
}

GBitmap *gbitmap_create_with_resource_system(ResAppNum app_num, uint32_t resource_id) {
  GBitmap *bitmap = prv_allocate_gbitmap();
  if (!bitmap) {
    return nullptr;
  }

  if (!gbitmap_init_with_resource_system(bitmap, app_num, resource_id)) {
    applib_free(bitmap);
    return nullptr;
  }

  return bitmap;
}

static bool prv_init_with_pbi_data(GBitmap *bitmap, uint8_t *data, size_t data_size,
                                   bool is_builtin) {
  const size_t addr_offset = offsetof(BitmapData, data);
  if (data_size < addr_offset) {
    return false;
  }

  // Initialize our metadata
  prv_init_with_data(bitmap, data);
  if (is_builtin) {
    // for builtin resources, we don't do the extra bitmap manipulation below.
    return true;
  }

  // Verify the metadata is valid
  const GBitmapFormat format = gbitmap_get_format(bitmap);
  const uint32_t pixel_data_bytes = bitmap->row_size_bytes * bitmap->bounds.size.h;
  const uint32_t required_total_size_bytes = addr_offset +                     // header size
                                             pixel_data_bytes +                // pixel data
                                             gbitmap_get_palette_size(format); // palette data

  const uint32_t required_row_size_bits =
      (bitmap->bounds.size.w * gbitmap_get_bits_per_pixel(format));
  // Convert from 8 bits in a byte, taking care to round up to the next whole byte.
  const uint32_t required_row_size_bytes = PBL_DIV_ROUND_UP(required_row_size_bits, 8);

  // A circular bitmap needs row infos, which a resource cannot carry
  if (format > GBitmapFormat4BitPalette || data_size != required_total_size_bytes ||
      required_row_size_bytes > bitmap->row_size_bytes) {
    PBL_LOG_WRN("Bitmap metadata is inconsistent! data_size %u", (unsigned int)data_size);
    PBL_LOG_WRN("format %u row_size_bytes %" PRIu16 " width %" PRId16 " height %" PRId16, format,
                bitmap->row_size_bytes, bitmap->bounds.size.w, bitmap->bounds.size.h);
    return false;
  }

  // Move the actual pixel data up to the front of the buffer.
  // This way bitmap->addr points to the start of the buffer and can be directly freed.
  memmove(data, data + addr_offset, data_size - addr_offset);
  bitmap->addr = data;
  bitmap->info.is_bitmap_heap_allocated = true;

  // Move where the palette now points to, palette is positioned right after the pixel data
  if (gbitmap_get_palette_size(format) > 0) {
    bitmap->palette =
        (GColor *)((uint8_t *)bitmap->addr + (bitmap->row_size_bytes * bitmap->bounds.size.h));
  }

  return true;
}

bool gbitmap_init_with_resource_system(GBitmap *bitmap, ResAppNum app_num, uint32_t resource_id) {
  if (!bitmap) {
    return false;
  }

  memset(bitmap, 0, prv_gbitmap_size());

  const size_t data_size = sys_resource_size(app_num, resource_id);
  uint8_t *data = applib_resource_mmap_or_load(app_num, resource_id, 0, data_size, false);
  if (!data) {
    return false;
  }

  // Scan the resource data to see if it contains PNG data
  if (gbitmap_png_data_is_png(data, data_size)) {
    const bool result = gbitmap_init_with_png_data(bitmap, data, data_size);
    // the actual pixels live uncompressed on the heap now, we can free the PNG data
    applib_resource_munmap_or_free(data);
    return result;
  }

  const bool mmapped = applib_resource_is_mmapped(data);
  if (prv_init_with_pbi_data(bitmap, data, data_size, mmapped)) {
    // in order to make memory-mapped bitmaps work, we need to decrement the reference counter
    // when we destroy it. This case is different from a sub-bitmap that shares the bitmap
    // data. We use .is_bitmap_heap_allocated=true here so that bitmap_deinit() can take care
    // of it.
    // As the pixel data is either memory-mapped or heap-allocated we always say "true"
    bitmap->info.is_bitmap_heap_allocated = true;
    return true;
  } else {
    applib_resource_munmap_or_free(data);
    return false;
  }
}

void gbitmap_destroy(GBitmap *bitmap) {
  if (!bitmap) {
    return;
  }

  if (process_manager_compiled_with_legacy2_sdk()) {
    if (gbitmap_get_info(bitmap).is_bitmap_heap_allocated) {
      applib_resource_munmap_or_free(bitmap->addr);
    }
  } else {
    gbitmap_deinit(bitmap);
  }
  applib_free(bitmap);
}
