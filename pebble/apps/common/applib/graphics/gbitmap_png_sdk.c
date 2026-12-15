/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "gbitmap_size.h"

#include <string.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/graphics/gbitmap_png.h>
#include <pebble/syscalls.h>

GBitmap *gbitmap_create_from_png_data(const uint8_t *png_data, size_t png_data_size) {
  GBitmap *bitmap = applib_type_malloc(GBitmap);
  if (bitmap) {
    memset(bitmap, 0, sizeof(GBitmap));
    gbitmap_init_with_png_data(bitmap, png_data, png_data_size);
  }
  return bitmap;
}

// ! Distance from current resource cursor to next IDAT/fdAT chunk including that chunks data
int32_t png_seek_chunk_in_resource(uint32_t resource_id, uint32_t offset, bool seek_framedata,
                                   bool *found_actl) {
  ResAppNum app_num = sys_get_current_resource_num();
  return png_seek_chunk_in_resource_system(app_num, resource_id, offset, seek_framedata,
                                           found_actl);
}

int32_t png_seek_chunk_in_resource_system(ResAppNum app_num, uint32_t resource_id, uint32_t offset,
                                          bool seek_framedata, bool *found_actl) {
  return gbitmap_png_seek_chunk(app_num, resource_id, offset, seek_framedata, found_actl);
}
