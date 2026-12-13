/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/platform.h>
#include <pebble/graphics/ui/status_bar_layer.h>

//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup StatusBarLayer
//!     @{

//! The fixed height of the status bar, including separator height, for all platforms.
#define _STATUS_BAR_LAYER_HEIGHT(plat)                                                  \
  PBL_PLATFORM_SWITCH(plat, /*aplite*/ 16, /*basalt*/ 16, /*chalk*/ 24, /*diorite*/ 16, \
                      /*emery*/ 20, /*flint*/ 16, /*gabbro*/ 20)

//! The fixed height of the status bar, including separator height
#define STATUS_BAR_LAYER_HEIGHT _STATUS_BAR_LAYER_HEIGHT(PBL_PLATFORM_TYPE_CURRENT)

//! The height of the status bar when rendering the "Big & Bold" clock, including
//! separator height, for all platforms.
#define _STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT(plat)                                                  \
  PBL_PLATFORM_SWITCH(plat, /*aplite*/ 20, /*basalt*/ 20, /*chalk*/ 24,                            \
                      /* already tall enough; only the font grows */ /*diorite*/ 20, /*emery*/ 26, \
                      /*flint*/ 20, /*gabbro*/ 26)

//! The "Big & Bold" status bar height for the current platform.
#define STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT \
  _STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT(PBL_PLATFORM_TYPE_CURRENT)

//! The height of the status bar when rendering the "Bigger & Bolder" clock, including separator
//! height, for all platforms.
#define _STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT(plat)                                 \
  PBL_PLATFORM_SWITCH(plat, /*aplite*/ 22, /*basalt*/ 22, /*chalk*/ 28, /*diorite*/ 22, \
                      /*emery*/ 26, /*flint*/ 22, /*gabbro*/ 32)

//! The "Bigger & Bolder" status bar height for the current platform.
#define STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT \
  _STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT(PBL_PLATFORM_TYPE_CURRENT)

//! The height of the status bar when rendering the "Huge" clock, including separator height,
//! for all platforms. Round displays need more, so that the clock clears the curve of the screen.
#define _STATUS_BAR_LAYER_HUGE_HEIGHT(plat)                                             \
  PBL_PLATFORM_SWITCH(plat, /*aplite*/ 25, /*basalt*/ 25, /*chalk*/ 36, /*diorite*/ 25, \
                      /*emery*/ 29, /*flint*/ 25, /*gabbro*/ 52)

//! The "Huge" status bar height for the current platform.
#define STATUS_BAR_LAYER_HUGE_HEIGHT _STATUS_BAR_LAYER_HUGE_HEIGHT(PBL_PLATFORM_TYPE_CURRENT)

//!     @} // end addtogroup StatusBarLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
