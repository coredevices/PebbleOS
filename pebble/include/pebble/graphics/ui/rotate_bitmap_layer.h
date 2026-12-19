/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/rot_bitmap_layer.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/ui/layer.h>

//! @file rotate_bitmap_layer.h
//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup RotBitmapLayer
//! \brief Layer that displays a rotated bitmap image.
//!
//! A RotBitmapLayer is like a \ref BitmapLayer but has the ability to be rotated (by default,
//! around its center). The amount of rotation is specified using \ref rot_bitmap_layer_set_angle()
//! or \ref rot_bitmap_layer_increment_angle(). The rotation argument to those functions is
//! specified as an amount of clockwise rotation, where the value 0x10000 represents a full 360
//! degree rotation and 0 represent no rotation, and it scales linearly between those values, just
//! like \ref sin_lookup.
//!
//! The center of rotation in the source bitmap is always placed at the center of the RotBitmapLayer
//! and the size of the RotBitmapLayer is automatically calculated so that the entire Bitmap can fit
//! in at all rotation angles.
//!
//! For example, if the image is 10px wide and high, the RotBitmapLayer will be 14px wide (
//! sqrt(10^2+10^2) ).
//!
//! By default, the center of rotation in the source bitmap is the center of the bitmap but you can
//! call \ref rot_bitmap_set_src_ic() to change the center of rotation.
//!
//! @note RotBitmapLayer has performance limitations that can degrade user
//! experience (see \ref graphics_draw_rotated_bitmap). Use sparingly.
//!     @{

//! The data structure of a RotBitmapLayer, containing a Layer data structure, a pointer to
//! the GBitmap, and all necessary state to draw itself (the clip color, the rotation, center of
//! rotation and the compositing mode).
//! @note a `RotBitmapLayer *` can safely be casted to a `Layer *` and can thus be used
//! with all other functions that take a `Layer *` as an argument.
//! <br/>For example, the following is legal:
//! \code{.c}
//! RotBitmapLayer bitmap_layer;
//! ...
//! layer_set_hidden((Layer *)&bitmap_layer, true);
//! \endcode

typedef struct RotBitmapLayer {
  Layer layer;
  GBitmap *bitmap;

  //! the color to use in the regions covered by the dest rect, but not by the rotated src rect
  GColor8 corner_clip_color;

  int32_t rotation; //! angle to rotate this by when drawing
  GPoint
      src_ic; //! the instance center (pivot) of the src bitmap, relative to the src bitmap bounds
  GPoint
      dest_ic; //! the instance center (pivot) of the dest bitmap, kept in the center of the frame
  // TODO: better name than "instance center"???

  GCompOp compositing_mode;
} RotBitmapLayer;

/**
initializes the bitmap to render with clear background and corner clip,
and as a square layer with dimensions of the diagonal for the bitmap,
with the IC's situated in the center of the bitmap and layer, respectively
**/
void rot_bitmap_layer_init(RotBitmapLayer *image, GBitmap *bitmap);

void rot_bitmap_layer_deinit(RotBitmapLayer *bitmap);

//! Gets the "root" Layer of the RotBitmapLayer, which is the parent for the sub-
//! layers used for its implementation.
//! @param rot_bitmap_layer Pointer to the RotBitmapLayer for which to get the "root" Layer
//! @return The "root" Layer of the RotBitmapLayer.
//! @internal
//! @note The result is always equal to `(Layer *) rot_bitmap_layer`.
Layer *rot_bitmap_layer_get_layer(const RotBitmapLayer *rot_bitmap_layer);

void rot_bitmap_layer_set_corner_clip_color_2bit(RotBitmapLayer *bitmap, GColor2 color);

//! Sets the compositing mode of how the bitmap image is composited onto what has been drawn beneath
//! the RotBitmapLayer. By default this is \ref GCompOpAssign, i.e. transparency disabled. The
//! RotBitmapLayer is automatically marked dirty after this operation.
//! @param bitmap The RotBitmapLayer on which to change the rotation
//! @param mode The compositing mode to set
//! @see \ref GCompOp for visual examples of the different compositing modes.
void rot_bitmap_set_compositing_mode(RotBitmapLayer *bitmap, GCompOp mode);

//!     @} // end addtogroup RotBitmapLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
