/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/microphone.h>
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

//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
