/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/ui/action_menu_window.h>

//! @addtogroup UI
//! @{
//!   @addtogroup ActionMenu
//!   @{

//! Open a new ActionMenu.
//! The ActionMenu acts much like a window. It fills the whole screen and handles clicks.
//! @param config the configuration info for this new ActionMenu
//! @return the new ActionMenu
ActionMenu *app_action_menu_open(ActionMenuConfig *config);

//!   @} // end addtogroup ActionMenu
//! @} // end addtogroup UI
