/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/ui/window_manager.h
//! The application keeps the window stacks. The toolkit asks it about their windows here.

#pragma once

#include <stdbool.h>

#include <pebble/graphics/ui/click_internal.h>
#include <pebble/graphics/ui/window.h>

struct TouchNavState;

//! The window on top of the window stacks of the calling process.
Window *window_manager_get_top_window(void);

//! Whether @p window is shown.
bool window_manager_is_window_visible(Window *window);

//! Whether @p window gets the input.
bool window_manager_is_window_focused(Window *window);

//! The click manager handling the buttons for @p window.
ClickManager *window_manager_get_window_click_manager(Window *window);

//! The recognizer manager handling touches for @p window.
RecognizerManager *window_manager_get_window_recognizer_manager(Window *window);

//! The touch navigation state of the calling process.
struct TouchNavState *window_manager_get_touch_nav_state(void);

//! Called when @p window is about to be pushed on its window stack.
void window_manager_window_will_push(Window *window);

//! Called when @p window is removed while a transition to it runs.
void window_manager_window_removed_in_transition(Window *window);
