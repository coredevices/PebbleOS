/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup UI
//! @{

//! @addtogroup Preferences
//!
//! \brief Values recommended by the system
//!
//! @{

//! Get the recommended amount of milliseconds a result window should be visible before it should
//! automatically close.
//! @note It is the application developer's responsibility to automatically close a result window.
//! @return The recommended result window timeout duration in milliseconds
uint32_t preferred_result_display_duration(void);

//! PreferredContentSize represents the display scale of all the app's UI components. The enum
//! contains all sizes that all platforms as a whole are capable of displaying, but each individual
//! platform may not be able to display all sizes.
//! @note As of version 4.1, platforms other than Emery cannot display extra large and Emery itself
//! cannot display small.
typedef enum PreferredContentSize {
  PreferredContentSizeSmall,
  PreferredContentSizeMedium,
  PreferredContentSizeLarge,
  PreferredContentSizeExtraLarge,
  NumPreferredContentSizes,
} PreferredContentSize;

//! Returns the user's preferred content size representing the scale of all the app's UI components
//! should use for display.
//! @return The user's \ref PreferredContentSize setting.
PreferredContentSize preferred_content_size(void);

#if defined(PBL_SDK_HEADERS)

//! Users can toggle Quiet Time manually or on schedule. Watchfaces and apps should respect this
//! choice and avoid disturbing actions such as vibration if quiet time is active.
//! @return True, if Quiet Time is currently active.
bool quiet_time_is_active(void);

#endif // PBL_SDK_HEADERS

//! @} // group Preferences

//! @} // group UI
