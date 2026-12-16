/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/text_layer.h>
#include <pebble/graphics/text/text.h>
#include <pebble/graphics/ui/layer.h>

//! @file text_layer.h
//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup TextLayer
//! \brief Layer that displays and formats a text string.
//!
//! ![](text_layer.png)
//! The geometric information (bounds, frame) of the Layer
//! is used as the "box" in which the text is drawn. The \ref TextLayer also has a number of
//! other properties that influence how the text is drawn. Most important of these properties are:
//! a pointer to the string to draw itself, the font, the text color, the background color of the
//! layer, the overflow mode and alignment of the text inside the layer.
//! @see Layer
//! @see TextDrawing
//! @see Fonts
//!     @{

//! The data structure of a TextLayer.
//! @note a `TextLayer *` can safely be casted to a `Layer *` and can thus be used
//! with all other functions that take a `Layer *` as an argument.
//! <br/>For example, the following is legal:
//! \code{.c}
//! TextLayer text_layer;
//! ...
//! layer_set_hidden((Layer *)&text_layer, true);
//! \endcode
typedef struct TextLayer {
  Layer layer;
  const char *text;
  GFont font;
  GTextLayoutCacheRef layout_cache;
  GColor8 text_color;
  GColor8 background_color;
  GTextOverflowMode overflow_mode : 2;
  GTextAlignment text_alignment : 2;
  bool should_cache_layout : 1;
} TextLayer;

//! Initializes the TextLayer with given frame
//! All previous contents are erased and the following default values are set:
//! * Font: Raster Gothic Boldface 14-point or 18-point depending on the platform
//! * Text Alignment: \ref GTextAlignmentLeft
//! * Text color: \ref GColorBlack
//! * Background color: \ref GColorWhite
//! * Clips: `true`
//! * Hidden: `false`
//! * Caching: `false`
//!
//! The text layer is automatically marked dirty after this operation.
//! @param text_layer The TextLayer to initialize
//! @param frame The frame with which to initialize the TextLayer
void text_layer_init(TextLayer *text_layer, const GRect *frame);

//! Deinitializes the TextLayer and frees any caches.
//! @param text_layer The TextLayer to deinitialize
//! @internal
//! @see text_layer_set_should_cache_layout
//! @note This MUST be called after discarding the text layer when using layout caching.
void text_layer_deinit(TextLayer *text_layer);

//! Gets the "root" Layer of the text layer, which is the parent for the sub-
//! layers used for its implementation.
//! @param text_layer Pointer to the TextLayer for which to get the "root" Layer
//! @return The "root" Layer of the text layer.
//! @internal
//! @note The result is always equal to `(Layer *) text_layer`.
Layer *text_layer_get_layer(TextLayer *text_layer);

//! @internal
//! Draws the text in the system theme's foreground color, resolved when drawing so it follows
//! dark mode flips. Undone by \ref text_layer_set_text_color.
void text_layer_set_text_color_follows_theme(TextLayer *text_layer);

//! @internal
//! Sets whether or not the text layer should cache text layout information.
//! By default, layout caching is off (false). Layout caches store the max used
//! height and width of a text layer.
//! NOTE: when using cached layouts, text_layer_deinit() MUST be called at some
//! point in time to prevent memory leaks from occurring.
void text_layer_set_should_cache_layout(TextLayer *text_layer, bool should_cache_layout);

//! @internal
//! Calculates the size occupied by the current text of the TextLayer
//! @param ctx the current graphics context
//! @param text_layer the TextLayer for which to calculate the text's size
//! @return The size occupied by the current text of the TextLayer. If the text
//! string is not valid UTF-8 or NULL, the size returned will be (0,0).
//! @note Because of an implementation detail, it is necessary to pass in the current graphics
//! context, even though this function does not draw anything.
//! @internal
//! @see \ref app_get_current_graphics_context()
GSize text_layer_get_content_size(GContext *ctx, TextLayer *text_layer);

//! Set the vertical line spacing delta for the TextLayer
//! @param text_layer The TextLayer of which to set the line spacing delta
//! @param delta The vertical line spacing delta in pixels
void text_layer_set_line_spacing_delta(TextLayer *text_layer, int16_t delta);

//!     @} // end addtogroup TextLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI

//! @internal
void text_layer_init_with_parameters(TextLayer *text_layer, const GRect *frame, const char *text,
                                     GFont font, GColor text_color, GColor back_color,
                                     GTextAlignment text_align, GTextOverflowMode overflow_mode);
