/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/scroll_layer.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/ui/layer.h>

// Forward declare ScrollLayer to avoid cyclic header include for scroll_layer <-> content_indicator
struct ScrollLayer;
typedef struct ScrollLayer ScrollLayer;

//! @file content_indicator.h
//! @addtogroup UI
//! @{
//!   @addtogroup ContentIndicator
//! \brief Convenience class for rendering arrows to indicate additional content
//!   @{

struct ContentIndicator;
typedef struct ContentIndicator ContentIndicator;

//! @internal
//! Initializes the given ContentIndicator.
//! @param content_indicator The ContentIndicator to initialize.
void content_indicator_init(ContentIndicator *content_indicator);

//! @internal
//! Deinitializes the given ContentIndicator.
//! @param content_indicator The ContentIndicator to deinitialize.
void content_indicator_deinit(ContentIndicator *content_indicator);

//! @internal
//! Draw an arrow in a rect.
//! @param ctx The graphics context we are drawing in
//! @param frame The rectangle to draw the arrow in
//! @param direction The direction that the arrow points in
//! @param GColor fg_color The fill color of the arrow
//! @param GColor bg_color The fill color of the background
//! @param GAlign alignment The alignment of the arrow within the provided bounds
void content_indicator_draw_arrow(GContext *ctx, const GRect *frame,
                                  ContentIndicatorDirection direction, GColor fg_color,
                                  GColor bg_color, GAlign alignment);

//! @internal
//! Draws the arrow of a configured direction over the background of the layer's window, resolved
//! when drawing so it follows dark mode flips.
//! @param foreground Also draw the arrow in the system theme's foreground color
void content_indicator_set_colors_follow_theme(ContentIndicator *content_indicator,
                                               ContentIndicatorDirection direction,
                                               bool foreground);

//!   @} // end addtogroup ContentIndicator
//! @} // end addtogroup UI
