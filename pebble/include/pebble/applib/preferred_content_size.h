/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/ui/content_size.h>

#if !PUBLIC_SDK
#include <pebble/applib/platform.h>
#endif

#if !PUBLIC_SDK
//! Use display height to determine default content size: larger displays (>= 200px height) use
//! Large
#if PBL_DISPLAY_HEIGHT >= 200
#define PreferredContentSizeDefault PreferredContentSizeLarge
#else
#define PreferredContentSizeDefault PreferredContentSizeMedium
#endif
#endif

//! @internal
//! Switch on a PreferredContentSize. Defaults to SMALL value.
//! @note Optimal use of this does _not_ call a function for the `SIZE` argument! If you do, it
//! will be _evaluated on every comparison_, which is unlikely to be what you want!
#define PREFERRED_CONTENT_SIZE_SWITCH(SIZE, SMALL, MEDIUM, LARGE, EXTRALARGE) \
  ((SIZE == PreferredContentSizeMedium)       ? (MEDIUM)                      \
   : (SIZE == PreferredContentSizeLarge)      ? (LARGE)                       \
   : (SIZE == PreferredContentSizeExtraLarge) ? (EXTRALARGE)                  \
                                              : (SMALL))

//! Returns the user's preferred content size representing the scale of all the app's UI components
//! should use for display.
//! @return The user's \ref PreferredContentSize setting.
PreferredContentSize preferred_content_size(void);
