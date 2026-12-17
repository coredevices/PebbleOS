/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/draw/gbitmap_png.h>
#include <pebble/resource/resource.h>

//! @addtogroup Graphics
//! @{

//! @addtogroup GraphicsTypes
//! @{

//! Create a \ref GBitmap based on raw PNG data.
//! The resulting \ref GBitmap must be destroyed using \ref gbitmap_destroy().
//! The developer is responsible for freeing png_data following this call.
//! @note PNG decoding currently supports 1,2,4 and 8 bit palettized and grayscale images.
//! @param png_data PNG image data.
//! @param png_data_size PNG image size in bytes.
//! @return A pointer to the \ref GBitmap. `NULL` if the \ref GBitmap could not
//! be created
GBitmap *gbitmap_create_from_png_data(const uint8_t *png_data, size_t png_data_size);

//! @}

//! @}

//! @internal
int32_t png_seek_chunk_in_resource(uint32_t resource_id, uint32_t offset, bool seek_framedata,
                                   bool *found_actl);

//! @internal
//! This function returns the distance from an offset in a resource, from the specified app number,
//! to next IDAT/fdAT chunk including that chunks data
//! @param app_num the app resource space from which to read the resource
//! @param resource_id Resource to seek for PNG/APNG informational chunks
//! @param offset Position in resource (in bytes) to start seeking from
//! @param seek_framedata Option to seek framedata (FDAT/IDAT)
//! or framedata and frame control (FCTL/IDAT)
//! @param found_actl if not NULL, contains if the actl chunk was encountered during seeking
//! @return If seek_framedata is true, returns offset to FDAT or IDAT chunk
//! including chunk data size, otherwise returns offset to FCTL or IDAT
//! not including those chunks data size
int32_t png_seek_chunk_in_resource_system(ResAppNum app_num, uint32_t resource_id, uint32_t offset,
                                          bool seek_framedata, bool *found_actl);
