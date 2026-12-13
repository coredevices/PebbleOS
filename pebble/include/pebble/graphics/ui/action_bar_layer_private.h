/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/ui/action_bar_layer.h>

//! Firmware-only: whether the action bar sits on the right edge of the window.
//! Third-party apps always get the right edge so existing layouts keep working.
//! System and kernel UI follow left-hand display orientation.
bool action_bar_layer_is_on_right(void);

//! Side of \a action_bar: the one it took when added to a window, else the current preference.
bool action_bar_layer_side_is_right(const ActionBarLayer *action_bar);

//! X origin of the content area beside the action bar (0 when the bar is on the right).
int16_t action_bar_layer_get_content_origin_x(void);

//! Copy of \a bounds with the action-bar strip removed from the button side.
GRect action_bar_layer_preferred_inset_bounds(GRect bounds);

//! Copy of \a bounds for content centred on the display, with room for the
//! action bar on either edge. On round displays the bar overlays the display
//! edge, so its width is reserved symmetrically.
GRect action_bar_layer_centered_content_bounds(GRect bounds);

//! X origin that centres content \a width wide on the display. Mirrored when
//! the action bar is on the left, so left-hand layouts are exact mirrors.
int16_t action_bar_layer_centered_origin_x(int16_t width);

//! Horizontal insets that leave \a other_margin on the content side and room for the bar.
GEdgeInsets action_bar_layer_content_insets(int16_t other_margin);
