/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/gtypes.h
//!

#pragma once

#include <pebble/api/graphics_types.h>
#include <pebble/applib/platform.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble/resource/resource.h>

//! @addtogroup Graphics
//! @{
//!   @addtogroup GraphicsTypes
//!   @{

// Define to describe the proper display format
// as we don't share platform defines between SDK (e.g. snowy vs. basalt)
// and display_snowy.h is not included in SDK generator this looks a bit ugly here
#if PBL_RECT && PBL_BW
#define GBITMAP_NATIVE_FORMAT GBitmapFormat1Bit
#elif PBL_RECT && PBL_COLOR
#define GBITMAP_NATIVE_FORMAT GBitmapFormat8Bit
#elif PBL_ROUND && PBL_COLOR
#define GBITMAP_NATIVE_FORMAT GBitmapFormat8BitCircular
#else
#warning "Unknown platform"
#endif

// convenient macros to distinguish between rect and round
#if PBL_RECT

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On platforms with rectangular screen, the first expression will be chosen, the second otherwise.
#define PBL_IF_RECT_ELSE(if_true, if_false) (if_true)

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On platforms with round screen, the first expression will be chosen, the second otherwise.
#define PBL_IF_ROUND_ELSE(if_true, if_false) (if_false)

#elif PBL_ROUND

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On platforms with rectangular screen, the first expression will be chosen, the second otherwise.
#define PBL_IF_RECT_ELSE(if_true, if_false)  (if_false)

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On platforms with round screen, the first expression will be chosen, the second otherwise.
#define PBL_IF_ROUND_ELSE(if_true, if_false) (if_true)

#elifndef UNITTEST
#warning "Unknown screen shape"
#endif

// convenient macros to distinguish between bw and color
#if PBL_BW

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On black& white platforms, the first expression will be chosen, the second otherwise.
#define PBL_IF_BW_ELSE(if_true, if_false) (if_true)
//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On color platforms, the first expression will be chosen, the second otherwise.
#define PBL_IF_COLOR_ELSE(if_true, if_false) (if_false)

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On color platforms, the first expression will be chosen, the second otherwise.
#define COLOR_FALLBACK(color, bw) (bw)

#elif PBL_COLOR

//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On black& white platforms, the first expression will be chosen, the second otherwise.
#define PBL_IF_BW_ELSE(if_true, if_false)    (if_false)
//! Convenience macro to switch between two expression depending on the screen of the platform.
//! On color platforms, the first expression will be chosen, the second otherwise.
#define PBL_IF_COLOR_ELSE(if_true, if_false) (if_true)

//! Convenience macro allowing use of a fallback color for black and white platforms.
//! On color platforms, the first expression will be chosen, the second otherwise.
#define COLOR_FALLBACK(color, bw)            (color)

#elifndef UNITTEST
#warning "Unknown color depth"
#endif

#define DISP_FRAME (GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT))

//! @internal
uint8_t gbitmap_get_version(const GBitmap *bitmap);

GBitmapLegacy2 *gbitmap_create_blank_2bit(GSize size);

//! @internal
bool gbitmap_init_with_resource(GBitmap *bitmap, uint32_t resource_id);

//! @internal
GBitmap *gbitmap_create_with_resource_system(ResAppNum app_num, uint32_t resource_id);

//! @internal
//! @see gbitmap_init_with_resource
//! @param app_num The app's resource bank number
//! @return true if we were successful, false otherwise
bool gbitmap_init_with_resource_system(GBitmap *bitmap, ResAppNum app_num, uint32_t resource_id);

//!   @} // end addtogroup GraphicsTypes
//! @} // end addtogroup Graphics

//! @internal
BitmapInfo gbitmap_get_info(const GBitmap *bitmap);

//! @internal
//! A bitmap the drawing code can take as it is: the bitmap itself, or a copy in @p copy of one
//! of a 2.x app or without a version, made 1-bit.
const GBitmap *gbitmap_normalize(const GBitmap *bitmap, GBitmap *copy);
