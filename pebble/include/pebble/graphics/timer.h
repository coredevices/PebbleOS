/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/timer.h
//! Timers, which the application provides. Their callbacks run on the thread that registered them.

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct GraphicsTimer GraphicsTimer;

typedef void (*GraphicsTimerCallback)(void *data);

//! Calls @p callback with @p data in @p timeout_ms milliseconds.
//! @return The timer, NULL if it could not be registered
GraphicsTimer *graphics_timer_register(uint32_t timeout_ms, GraphicsTimerCallback callback,
                                       void *data);

//! Calls the callback of @p timer in @p timeout_ms milliseconds instead.
//! @return Whether the timer had not fired yet
bool graphics_timer_reschedule(GraphicsTimer *timer, uint32_t timeout_ms);

//! Cancels @p timer, if it has not fired yet.
void graphics_timer_cancel(GraphicsTimer *timer);
