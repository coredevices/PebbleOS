/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/byteorder.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/graphics/gbitmap_png.h>
#include <pebble/syscall/syscall.h>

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
  uint32_t current_offset = offset;
  bool actl_chunk_found = false; // ACTL chunk indicates PNG is an APNG

  struct png_chunk_marker {
    uint32_t length;
    uint32_t chunk_type;
  } marker;

  // we are assuming the current_offset is always left at the start of the next chunk
  // for alignment purposes
  size_t max_size = sys_resource_size(app_num, resource_id);

  while (current_offset + sizeof(marker) < max_size) {
    if (sizeof(marker) != sys_resource_load_range(app_num, resource_id, current_offset,
                                                  (uint8_t *)&marker, sizeof(marker))) {
      return -1;
    }

    // Need to byte swap it
    marker.length = pbl_be32_to_cpu(marker.length);
    marker.chunk_type = pbl_be32_to_cpu(marker.chunk_type);

    if (marker.chunk_type == CHUNK_ACTL) {
      actl_chunk_found = true;
    }

    if (seek_framedata) {
      if (marker.chunk_type == CHUNK_FDAT || marker.chunk_type == CHUNK_IDAT) {
        if (found_actl) {
          *found_actl = actl_chunk_found;
        }
        // current distance + data_length + chunk_parts
        return (current_offset - offset + marker.length + CHUNK_META_SIZE);
      }
    } else { // Seeking for data up to but not including FCTL or IDAT chunk (ie. image metadata)
      if (marker.chunk_type == CHUNK_IDAT || marker.chunk_type == CHUNK_FCTL) {
        if (found_actl) {
          *found_actl = actl_chunk_found;
        }
        // current distance to the beginning of this chunk
        return (current_offset - offset);
      }
    }
    current_offset += CHUNK_META_SIZE + marker.length;
  }
  return -1; // Error
}
