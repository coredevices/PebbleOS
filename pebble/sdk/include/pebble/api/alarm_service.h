/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <pebble/api/base.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup EventService
//! @{

//! @addtogroup AlarmService
//! @{

//! Peek at the next scheduled, enabled alarm.
//! @param timestamp_out Must point to a valid `time_t`. If an enabled alarm
//!        exists, it is set to the UTC time at which that alarm fires.
//! @return true if at least one enabled alarm is scheduled, false otherwise.
bool alarm_service_peek_next(time_t *timestamp_out) PBL_SDK_SYMBOL(alarm_service_peek_next, 121);

//! @} // group AlarmService

//! @} // group EventService

//! @} // group Foundation
