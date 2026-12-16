/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/launch_reason.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup LaunchReason Launch Reason
//!   \brief API for checking what caused the application to launch.
//!
//!   This includes the system, launch by user interaction (User selects the
//!   application from the launcher menu),
//!   launch by the mobile or a mobile companion application,
//!   or launch by a scheduled wakeup event for the specified application.
//!
//!   @{

//! Provides the method used to launch the current application.
//! @return The method or reason the current application was launched
AppLaunchReason app_launch_reason(void);

//! Get the argument passed to the app when it was launched.
//! @note Currently the only way to pass arguments to apps is by using an openWatchApp action
//! on a pin.
//! @return The argument passed to the app, or 0 if the app wasn't launched from a Launch App action
uint32_t app_launch_get_args(void);

//! Get the action that was used to quick launch the app.
//! @return The \ref AppQuickLaunchAction used to launch the app, or
//! APP_QUICK_LAUNCH_ACTION_NONE if the app was not launched via Quick Launch.
AppQuickLaunchAction app_launch_get_quick_launch_action(void);

//!   @} // group Launch_Reason
//! @} // group Foundation
