/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/platform.h>
#include <pebble/graphics/ui/action_bar_layer.h>

//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup ActionBarLayer
//!     @{

//! The width of the action bar in pixels, for all platforms.
#define _ACTION_BAR_WIDTH(plat)                                                         \
  PBL_PLATFORM_SWITCH(plat, /*aplite*/ 30, /*basalt*/ 30, /*chalk*/ 40, /*diorite*/ 30, \
                      /*emery*/ 34, /*flint*/ 30, /*gabbro*/ 40)

//! The width of the action bar in pixels.
#define ACTION_BAR_WIDTH _ACTION_BAR_WIDTH(PBL_PLATFORM_TYPE_CURRENT)

//!     @} // end addtogroup ActionBarLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
