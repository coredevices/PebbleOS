/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pebble/api/graphics_types.h>

//! @addtogroup Graphics
//! @{

//! @addtogroup Drawing Drawing Primitives
//! \brief Functions to draw into a graphics context
//!
//! Use these drawing functions inside a Layer's `.update_proc` drawing
//! callback. A `GContext` is passed into this callback as an argument.
//! This `GContext` can then be used with all of the drawing functions which
//! are documented below.
//! See \ref GraphicsContext for more information about the graphics context.
//!
//! Refer to \htmlinclude UiFramework.html (chapter "Layers") for a
//! conceptual overview of the drawing system, Layers and relevant code examples.
//!
//! Other drawing functions and related documentation:
//! * \ref TextDrawing
//! * \ref PathDrawing
//! * \ref GraphicsTypes
//! @{

//! Bit mask values to specify the corners of a rectangle.
//! The values can be combines using binary OR (`|`),
//! For example: the mask to indicate top left and bottom right corners can:
//! be created as follows: `(GCornerTopLeft | GCornerBottomRight)`
typedef enum {
  //! No corners
  GCornerNone = 0,
  //! Top-Left corner
  GCornerTopLeft = 1 << 0,
  //! Top-Right corner
  GCornerTopRight = 1 << 1,
  //! Bottom-Left corner
  GCornerBottomLeft = 1 << 2,
  //! Bottom-Right corner
  GCornerBottomRight = 1 << 3,
  //! All corners
  GCornersAll = GCornerTopLeft | GCornerTopRight | GCornerBottomLeft | GCornerBottomRight,
  //! Top corners
  GCornersTop = GCornerTopLeft | GCornerTopRight,
  //! Bottom corners
  GCornersBottom = GCornerBottomLeft | GCornerBottomRight,
  //! Left corners
  GCornersLeft = GCornerTopLeft | GCornerBottomLeft,
  //! Right corners
  GCornersRight = GCornerTopRight | GCornerBottomRight,
} GCornerMask;

//! Draws a pixel at given point in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param point The point at which to draw the pixel
void graphics_draw_pixel(GContext *ctx, GPoint point);

//! Draws line in the current stroke color, current stroke width and AA flag
//! @param ctx The destination graphics context in which to draw
//! @param p0 The starting point of the line
//! @param p1 The ending point of the line
void graphics_draw_line(GContext *ctx, GPoint p0, GPoint p1);

#if defined(PBL_SDK_HEADERS)

//! Draws a rectangle outline in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle for which to draw the outline
void graphics_draw_rect(GContext *ctx, GRect rect);

//! Fills a rectangle with the current fill color, optionally rounding all or a
//! selection of its corners.
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle to fill
//! @param corner_radius The rounding radius of the corners in pixels (maximum is 8 pixels)
//! @param corner_mask Bitmask of the corners that need to be rounded.
//! @see \ref GCornerMask
void graphics_fill_rect(GContext *ctx, GRect rect, uint16_t corner_radius, GCornerMask corner_mask);

#endif // PBL_SDK_HEADERS

//! Draws the outline of a circle in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param p The center point of the circle
//! @param radius The radius in pixels
void graphics_draw_circle(GContext *ctx, GPoint p, uint16_t radius);

//! Fills a circle in the current fill color
//! @param ctx The destination graphics context in which to draw
//! @param p The center point of the circle
//! @param radius The radius in pixels
void graphics_fill_circle(GContext *ctx, GPoint p, uint16_t radius);

#if defined(PBL_SDK_HEADERS)

//! Draws the outline of a rounded rectangle in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle defining the dimensions of the rounded rectangle to draw
//! @param radius The corner radius in pixels
void graphics_draw_round_rect(GContext *ctx, GRect rect, uint16_t radius);

//! Draws a bitmap into the graphics context, inside the specified rectangle
//! @param ctx The destination graphics context in which to draw the bitmap
//! @param bitmap The bitmap to draw
//! @param rect The rectangle in which to draw the bitmap
//! @note If the size of `rect` is smaller than the size of the bitmap,
//! the bitmap will be clipped on right and bottom edges.
//! If the size of `rect` is larger than the size of the bitmap,
//! the bitmap will be tiled automatically in both horizontal and vertical
//! directions, effectively drawing a repeating pattern.
//! @see GBitmap
//! @see GContext
void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bitmap, GRect rect);

#endif // PBL_SDK_HEADERS

//! A shortcut to capture the framebuffer in the native format of the watch.
//! @see graphics_capture_frame_buffer_format
GBitmap *graphics_capture_frame_buffer(GContext *ctx);

//! Captures the frame buffer for direct access, using the given format.
//! Graphics functions will not affect the frame buffer while it is captured.
//! The frame buffer is released when {@link graphics_release_frame_buffer} is called.
//! The frame buffer must be released before the end of a layer's `.update_proc`
//! for the layer to be drawn properly.
//!
//! While the frame buffer is captured calling {@link graphics_capture_frame_buffer}
//! will fail and return `NULL`.
//! @note When writing to the frame buffer, you should respect the visible boundaries of a
//! window on the screen. Use layer_get_frame(window_get_root_layer(window)).origin to obtain its
//! position relative to the frame buffer. For example, drawing to (5, 5) in the frame buffer
//! while the window is transitioning to the left with its origin at (-20, 0) would
//! effectively draw that point at (25, 5) relative to the window. For this reason you should
//! consider the window's root layer frame when calculating drawing coordinates.
//! @see GBitmap
//! @see GBitmapFormat
//! @see layer_get_frame
//! @see window_get_root_layer
//! @param ctx The graphics context providing the frame buffer
//! @param format The format in which the framebuffer should be captured. Supported formats
//! are \ref GBitmapFormat1Bit and \ref GBitmapFormat8Bit.
//! @return A pointer to the frame buffer. `NULL` if failed.
GBitmap *graphics_capture_frame_buffer_format(GContext *ctx, GBitmapFormat format);

//! Releases the frame buffer.
//! Must be called before the end of a layer's `.update_proc` for the layer to be drawn properly.
//!
//! If `buffer` does not point to the address previously returned by
//! {@link graphics_capture_frame_buffer} the frame buffer will not be released.
//! @param ctx The graphics context providing the frame buffer
//! @param buffer The pointer to frame buffer
//! @return True if the frame buffer was released successfully
bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer);

//! Whether or not the frame buffer has been captured by {@link graphics_capture_frame_buffer}.
//! Graphics functions will not affect the frame buffer until it has been released by
//! {@link graphics_release_frame_buffer}.
//! @param ctx The graphics context providing the frame buffer
//! @return True if the frame buffer has been captured
bool graphics_frame_buffer_is_captured(GContext *ctx);

#if defined(PBL_SDK_HEADERS)

//! Draws a rotated bitmap with a memory-sensitive 2x anti-aliasing technique
//! (using ray-finding instead of super-sampling), which is thresholded into a b/w bitmap for 1-bit
//! and color blended for 8-bit.
//! @note This API has performance limitations that can degrade user experience. Use sparingly.
//! @param ctx The destination graphics context in which to draw
//! @param src The source bitmap to draw
//! @param src_ic Instance center (single point unaffected by rotation) relative to source bitmap
//! @param rotation Angle of rotation. Rotation is an integer between 0 (no rotation)
//! and TRIG_MAX_ANGLE (360 degree rotation). Use \ref DEG_TO_TRIGANGLE to easily convert
//! degrees to the appropriate value.
//! @param dest_ic Where to draw the instance center of the rotated bitmap in the context.
void graphics_draw_rotated_bitmap(GContext *ctx, GBitmap *src, GPoint src_ic, int rotation,
                                  GPoint dest_ic);

#endif // PBL_SDK_HEADERS

//! Values to specify how a given rectangle should be used to derive an oval shape.
//! @see \ref graphics_fill_radial_internal
//! @see \ref graphics_draw_arc_internal
//! @see \ref gpoint_from_polar_internal
//! @see \ref grect_centered_from_polar
typedef enum {
  //! Places a circle at the center of the rectangle, with a diameter that matches
  //! the rectangle's shortest side.
  GOvalScaleModeFitCircle,
  //! Places a circle at the center of the rectangle, with a diameter that matches
  //! the rectangle's longest side.
  //! The circle may overflow the bounds of the rectangle.
  GOvalScaleModeFillCircle,
} GOvalScaleMode;

#if defined(PBL_SDK_HEADERS)

//! Draws a line arc clockwise between `angle_start` and `angle_end`, where 0° is
//! the top of the circle. If the difference between `angle_start` and `angle_end` is greater
//! than 360°, a full circle will be drawn.
//! @param ctx The destination graphics context in which to draw using the current
//!        stroke color and antialiasing setting.
//! @param rect The reference rectangle to derive the center point and radius (see scale_mode).
//! @param scale_mode Determines how rect will be used to derive the center point and radius.
//! @param angle_start Radial starting angle. Use \ref DEG_TO_TRIGANGLE to easily convert
//! degrees to the appropriate value.
//! @param angle_end Radial finishing angle. If smaller than `angle_start`, nothing will be drawn.
void graphics_draw_arc(GContext *ctx, GRect rect, GOvalScaleMode scale_mode, int32_t angle_start,
                       int32_t angle_end);

//! Fills a circle clockwise between `angle_start` and `angle_end`, where 0° is
//! the top of the circle. If the difference between `angle_start` and `angle_end` is greater
//! than 360°, a full circle will be drawn and filled. If `angle_start` is greater than
//! `angle_end` nothing will be drawn.
//! @note A simple example is drawing a 'Pacman' shape, with a starting angle of -225°, and
//! ending angle of 45°. By setting `inset_thickness` to a non-zero value (such as 30) this
//! example will produce the letter C.
//! @param ctx The destination graphics context in which to draw using the current
//! fill color and antialiasing setting.
//! @param rect The reference rectangle to derive the center point and radius (see scale).
//! @param scale_mode Determines how rect will be used to derive the center point and radius.
//! @param inset_thickness Describes how thick in pixels the radial will be drawn towards its
//!        center measured from the outside.
//! @param angle_start Radial starting angle. Use \ref DEG_TO_TRIGANGLE to easily convert
//! degrees to the appropriate value.
//! @param angle_end Radial finishing angle. If smaller than `angle_start`, nothing will be drawn.
void graphics_fill_radial(GContext *ctx, GRect rect, GOvalScaleMode scale_mode,
                          uint16_t inset_thickness, int32_t angle_start, int32_t angle_end);

//! Calculates a GPoint located at the angle provided on the perimeter of a circle defined by the
//! provided GRect.
//! @param rect The reference rectangle to derive the center point and radius (see scale_mode).
//! @param scale_mode Determines how rect will be used to derive the center point and radius.
//! @param angle The angle at which the point on the circle's perimeter should be calculated.
//! Use \ref DEG_TO_TRIGANGLE to easily convert degrees to the appropriate value.
//! @return The point on the circle's perimeter.
GPoint gpoint_from_polar(GRect rect, GOvalScaleMode scale_mode, int32_t angle);

//! Calculates a rectangle centered on the perimeter of a circle at a given angle.
//! Use this to construct rectangles that follow the perimeter of a circle as an input for
//! \ref graphics_fill_radial_internal or \ref graphics_draw_arc_internal,
//! e.g. to draw circles every 30 degrees on a watchface.
//! @param rect The reference rectangle to derive the circle's center point and radius (see
//!        scale_mode).
//! @param scale_mode Determines how rect will be used to derive the circle's center point and
//!        radius.
//! @param angle The angle at which the point on the circle's perimeter should be calculated.
//! Use \ref DEG_TO_TRIGANGLE to easily convert degrees to the appropriate value.
//! @param size Width and height of the desired rectangle.
//! @return The rectangle centered on the circle's perimeter.
GRect grect_centered_from_polar(GRect rect, GOvalScaleMode scale_mode, int32_t angle, GSize size);

#endif // PBL_SDK_HEADERS

//! @} // group Drawing

//! @} // group Graphics
