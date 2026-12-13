/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/ui/input.h
//! The buttons and touches the widgets of the calling process get, as the application arranges
//! them.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/graphics/draw/gtypes.h>

//! Whether the buttons are on the left of the display for a widget of the calling process.
//! @param follows_orientation Whether the widget asked to follow the display's orientation
bool graphics_input_buttons_on_left(bool follows_orientation);

//! Tells where the action bar is, for touches on it to act as its buttons.
//! @param frame The bar, in screen coordinates, or NULL when there is none
//! @param icon_mask The buttons with an icon, bit 0 being the up button
void graphics_input_set_action_bar(const GRect *frame, uint8_t icon_mask);

//! Whether touches navigate the widgets of the calling process.
bool graphics_input_touch_nav_enabled(void);
