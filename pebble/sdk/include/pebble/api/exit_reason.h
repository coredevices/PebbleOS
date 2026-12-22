/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup ExitReason Exit Reason
//!   \brief API for the application to notify the system of the reason it will exit.
//!
//!   If the application has not specified an exit reason before it exits, then the exit reason will
//!   default to APP_EXIT_NOT_SPECIFIED.
//!
//!   Only an application can set its exit reason. The system will not modify it.
//!
//! @{

#if defined(PBL_SDK_HEADERS)

//! AppExitReason is used to notify the system of the reason of an application exiting, which may
//! affect the part of the system UI that is presented after the application terminates.
typedef enum AppExitReason {
  APP_EXIT_NOT_SPECIFIED = 0,             //!< Exit reason not specified
  APP_EXIT_ACTION_PERFORMED_SUCCESSFULLY, //!< Application performed an action when it exited

  NUM_EXIT_REASONS //!< Number of AppExitReason options
} AppExitReason;

//! Set the app exit reason to a new reason.
//! @param exit_reason The new app exit reason
void exit_reason_set(AppExitReason exit_reason);

#endif // PBL_SDK_HEADERS

//! @} // group ExitReason

//! @} // group Foundation
