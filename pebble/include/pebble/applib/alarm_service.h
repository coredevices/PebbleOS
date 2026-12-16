/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <time.h>

#include <pebble/api/alarm_service.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup AlarmService
//! \brief Read-only access to the wearer's configured alarms.
//!
//! The AlarmService lets an app find out whether the wearer has an alarm set,
//! which is useful for showing an alarm indicator on a watchface. The system
//! supports up to 10 configured alarms. This API is read-only: apps cannot
//! create, modify, or delete the wearer's alarms.
//!   @{

//!   @} // group AlarmService
//! @} // group Foundation
