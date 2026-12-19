/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/number_window.h>
#include <pebble/graphics/ui/action_bar_layer.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>

//! @file number_window.h
//! @addtogroup UI
//! @{
//!   @addtogroup Window
//!   @{
//!     @addtogroup NumberWindow
//! \brief A ready-made Window prompting the user to pick a number
//!
//! ![](number_window.png)
//!     @{

//! A ready-made Window prompting the user to pick a number
struct NumberWindow;

//! Data structure of a NumberWindow.
//! @note a `NumberWindow *` can safely be casted to a `Window *` and can thus
//! be used with all other functions that take a `Window *` as an argument.
//! <br/>For example, the following is legal:
//! \code{.c}
//! NumberWindow number_window;
//! ...
//! window_stack_push((Window *)&number_window, true);
//! \endcode
typedef struct NumberWindow {
  //! Make sure this is the first member of this struct, we use that to cast from Layer* all the
  //! way up to NumberWindow* in prv_update_proc.
  Window window;

  ActionBarLayer action_bar;

  const char *label;

  int32_t value;
  int32_t max_val;
  int32_t min_val;
  int32_t step_size;

  NumberWindowCallbacks callbacks;
  void *callback_context;
} NumberWindow;

//! Initializes the NumberWindow.
//! @param numberwindow Pointer to the NumberWindow to initialize
//! @param label The title or prompt to display in the NumberWindow. Must be long-lived and cannot
//! be stack-allocated.
//! @param callbacks The callbacks
//! @param callback_context Pointer to application specific data that is passed
//! into the callbacks.
//! @note The number window is not pushed to the window stack. Use \ref window_stack_push() to do
//! this. See code fragment here: NumberWindow
void number_window_init(NumberWindow *numberwindow, const char *label,
                        NumberWindowCallbacks callbacks, void *callback_context);

//!     @} // end addtogroup NumberWindow
//!   @} // end addtogroup Window
//! @} // end addtogroup UI
