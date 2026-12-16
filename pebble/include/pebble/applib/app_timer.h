/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/timer.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup Timer
//!   \brief Can be used to execute some code at some point in the future.
//!   @{

//! An opaque handle to a timer
struct AppTimer;
typedef struct AppTimer AppTimer;

//! @internal
//! Registers a timer that ends up in callback being called repeatedly at a specified interval
//! @param timeout_ms The interval time in milliseconds from the current time
//! @param callback The callback that gets called at every interval
//! @param callback_data The data that will be passed to callback
//! @return A pointer to an `AppTimer` that can be used to later reschedule or cancel this timer
AppTimer *app_timer_register_repeatable(uint32_t timeout_ms, AppTimerCallback callback,
                                        void *callback_data, bool repeating);

//! @internal
//! Get the data passed to the app timer
void *app_timer_get_data(AppTimer *timer);

//! Waits for a certain amount of milliseconds
//! @param millis The number of milliseconds to wait for
void sys_psleep(int millis);

//!   @} // group Timer
//! @} // group Foundation
