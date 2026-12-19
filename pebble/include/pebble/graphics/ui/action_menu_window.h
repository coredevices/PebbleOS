/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/action_menu.h>
#include <pebble/graphics/ui/content_size.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_stack.h>

//! @file action_menu_window.h
//! @addtogroup UI
//! @{
//!   @addtogroup ActionMenu
//!
//! \brief Configurable menu that displays a hierarchy of selectable choices to the user
//!
//!   @{

struct ActionMenuItem;
//! An ActionMenuItem is an entry in the ActionMenu
//! You can think of it as a node in the action tree.
//! ActionMenuItems are either actions (i.e. leaf nodes) or levels.
typedef struct ActionMenuItem ActionMenuItem;

struct ActionMenuLevel;
typedef struct ActionMenuLevel ActionMenuLevel;

struct ActionMenu;
//! Callback executed immediately before the ActionMenu closes.
//! @param menu the ActionMenu
//! @param performed_action the ActionMenuItem for the action that was performed,
//! NULL if the ActionMenu is closing without an action being selected by the user
//! @param context the context passed to the ActionMenu
typedef void (*ActionMenuWillCloseCb)(ActionMenu *menu, const ActionMenuItem *performed_action,
                                      void *context);

//! @internal
//! Open a new ActionMenu.
//! The ActionMenu acts much like a window. It fills the whole screen and handles clicks.
//! @param window_stack The \ref WindowStack to push the ActionMenu to
//! @param config the configuration info for this new ActionMenu
//! @return the new ActionMenu
ActionMenu *action_menu_open(WindowStack *window_stack, ActionMenuConfig *config);

//! @internal
//! Render the ActionMenu at the given content size instead of the system Text Size setting.
//! @param action_menu the ActionMenu
//! @param size the content size, or NumPreferredContentSizes to follow the system setting
void action_menu_set_content_size(ActionMenu *action_menu, PreferredContentSize size);

//! Check if an ActionMenu is frozen.
bool action_menu_is_frozen(ActionMenu *action_menu);

//! @internal
void action_menu_set_align(ActionMenuConfig *config, ActionMenuAlign align);

//!   @} // end addtogroup ActionMenu
//! @} // end addtogroup UI
