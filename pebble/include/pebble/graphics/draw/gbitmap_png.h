/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/graphics/draw/gtypes.h>
#include <upng.h>

//! This function scans the data array for the PNG file signature
//! @param data to check for the PNG signature
//! @param data_size size of data array in bytes
//! @return True if the data starts with a PNG file signature
bool gbitmap_png_data_is_png(const uint8_t *data, size_t data_size);

//! @addtogroup Graphics
//! @{
//!   @addtogroup GraphicsTypes Graphics Types
//!   @{

bool gbitmap_init_with_png_data(GBitmap *bitmap, const uint8_t *data, size_t data_size);

//!   @} // end addtogroup GraphicsTypes
//! @} // end addtogroup Graphics

//! This function retrieves a GColor8 color palette from a PNG loaded by uPNG
//! @param upng Pointer to upng containing loaded PNG data
//! @param[out] palette_out Handle to GColor8 palette to allocate and fill with GColor8 palette
//! @return Count of colors in palette, 0 otherwise
uint16_t gbitmap_png_load_palette(upng_t *upng, GColor8 **palette_out);

//! This function retrieves a transparent gray matching value from a PNG loaded by uPNG
//! @param upng Pointer to upng containing loaded PNG data
//! @return Transparent gray value for grayscale PNGs if found, -1 otherwise
int32_t gbitmap_png_get_transparent_gray_value(upng_t *upng);

//! This function checks if the format of the loaded upng header is supported
//! @param upng Pointer to upng containing loaded PNG header
//! @return True if supported, False otherwise
bool gbitmap_png_is_format_supported(upng_t *upng);

//! Distance from @p offset in resource @p resource_id of @p store to the next frame data chunk,
//! including its data, or with @p seek_framedata false, to the first frame control or image data.
//! @param[out] found_actl Whether an animation control chunk was found, if not NULL
//! @return The distance, -1 on error
int32_t gbitmap_png_seek_chunk(uint32_t store, uint32_t resource_id, uint32_t offset,
                               bool seek_framedata, bool *found_actl);
