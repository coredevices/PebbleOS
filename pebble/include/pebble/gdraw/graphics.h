/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once
#include <pebble/gdraw/gcontext.h>
#include <pebble/gdraw/graphics_bitmap.h>
#include <pebble/gdraw/graphics_circle.h>
#include <pebble/gdraw/graphics_line.h>
#include <pebble/gdraw/gtypes.h>

//! @file graphics/graphics.h
//! Defines the base graphics subsystem including the screen buffer. Users of these
//! functions should call graphics_set_pixel to draw to the memory-backed buffer, and
//! then graphics_flush to actually apply these changes to the display.

//! @addtogroup Graphics
//! @{

//!   @addtogroup Drawing Drawing Primitives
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
//!   @{

//! Draws a pixel at given point in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param point The point at which to draw the pixel
void graphics_draw_pixel(GContext *ctx, GPoint point);

//! Fills a rectangle with the current fill color
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle to fill
//! @see graphics_fill_round_rect
void graphics_fill_rect(GContext *ctx, const GRect *rect);

//! Draws a rectangle outline in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle for which to draw the outline
void graphics_draw_rect_by_value(GContext *ctx, GRect rect);
void graphics_draw_rect(GContext *ctx, const GRect *rect);
void graphics_draw_rect_precise(GContext *ctx, const GRectPrecise *rect);

//! Fills a rectangle with the current fill color, optionally rounding all or a
//! selection of its corners.
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle to fill
//! @param corner_radius The rounding radius of the corners in pixels (maximum is 8 pixels)
//! @param corner_mask Bitmask of the corners that need to be rounded.
//! @see \ref GCornerMask
void graphics_fill_round_rect_by_value(GContext *ctx, GRect rect, uint16_t corner_radius,
                                       GCornerMask corner_mask);
void graphics_fill_round_rect(GContext *ctx, const GRect *rect, uint16_t corner_radius,
                              GCornerMask corner_mask);

//! Draws the outline of a rounded rectangle in the current stroke color
//! @param ctx The destination graphics context in which to draw
//! @param rect The rectangle defining the dimensions of the rounded rectangle to draw
//! @param radius The corner radius in pixels
void graphics_draw_round_rect_by_value(GContext *ctx, GRect rect, uint16_t radius);
void graphics_draw_round_rect(GContext *ctx, const GRect *rect, uint16_t radius);

//! Whether or not the frame buffer has been captured by {@link graphics_capture_frame_buffer}.
//! Graphics functions will not affect the frame buffer until it has been released by
//! {@link graphics_release_frame_buffer}.
//! @param ctx The graphics context providing the frame buffer
//! @return True if the frame buffer has been captured
bool graphics_frame_buffer_is_captured(GContext *ctx);

//! @internal
//! Captures the frame buffer if it is in the native format.
GBitmap *graphics_capture_frame_buffer_native(GContext *ctx);

//! @internal
//! Releases the frame buffer of graphics_capture_frame_buffer_native().
bool graphics_release_frame_buffer_native(GContext *ctx, GBitmap *buffer);

//!   @} // end addtogroup Drawing
//! @} // end addtogroup Graphics
