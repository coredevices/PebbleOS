/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/ui/layer.h>

//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{

//! Get the largest unobstructed bounds rectangle of a layer.
//! @param layer The layer for which to get the unobstructed bounds.
//! @return The unobstructed bounds of the layer.
//! @see UnobstructedArea
GRect layer_get_unobstructed_bounds_by_value(const Layer *layer);
void layer_get_unobstructed_bounds(const Layer *layer, GRect *bounds_out);

//! Get the part of a layer's bounds that is safe to draw in: all of which is seen, whatever the
//! display. On a rectangular display that is its unobstructed bounds. A round display cuts the
//! corners of what is drawn to it, and there it is what of those lies in the largest upright
//! rectangle within the display.
//!
//! It is a place for content that must not be cut, such as text and controls. Draw backgrounds
//! to the bounds of the layer all the same.
//! @param layer The layer for which to get the safe bounds.
//! @return The safe bounds of the layer, in its own coordinate system.
//! @see layer_get_unobstructed_bounds
GRect layer_get_safe_bounds_by_value(const Layer *layer);
void layer_get_safe_bounds(const Layer *layer, GRect *bounds_out);

//! Get the area next to the system Listening indicator, for the app's own content while it uses
//! the microphone. On rectangular displays the indicator is a bar along the bottom of the screen
//! that shrinks into a square in the bottom-left corner after a few seconds. The bar's height stays
//! obstructed (see \ref layer_get_unobstructed_bounds) and this is the rest of it, to the right of
//! the square: a place for a timer, a level meter or a hint.
//!
//! Draw in it whenever this returns true. The bar covers it at first and uncovers it as it shrinks,
//! so there is nothing to time. It keeps the bar's height while the indicator slides in and out,
//! so what is drawn in it moves with the indicator. The app redraws whenever it moves, as for the
//! unobstructed area.
//!
//! It is true from when the app starts using the microphone until the indicator has slid away.
//! On round displays the indicator is a small dome that leaves no room, so this is always false:
//! show that content in the unobstructed area instead.
//! @param layer The layer for which to get the area, in its coordinates. The area is clipped to
//! the layer's sides, but not to its top or bottom.
//! @param bounds_out The area, or an empty rectangle when there is none.
//! @return false when the app is not using the microphone, on round displays and when the area is
//! beside the layer.
//! @see UnobstructedArea
bool layer_get_mic_accessory_bounds(const Layer *layer, GRect *bounds_out);

//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
