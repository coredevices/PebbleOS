/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/ui/clock.h
//! The wall clock, which the application keeps.

#pragma once

#include <stddef.h>

//! A subscription to the ticks of the clock, which the application keeps
typedef struct GraphicsClockSubscription {
  void *storage[5];
} GraphicsClockSubscription;

//! Has the application call graphics_clock_tick() with @p subscription on every tick of the
//! clock, on the calling thread.
void graphics_clock_subscribe(GraphicsClockSubscription *subscription);

//! Stops the calls of a subscription.
void graphics_clock_unsubscribe(GraphicsClockSubscription *subscription);

//! Called by the application on a tick of the clock for @p subscription, with the local minute
//! of the day.
void graphics_clock_tick(GraphicsClockSubscription *subscription, int minute_of_day);

//! Writes the local time, formatted as the user prefers, to @p buffer.
void graphics_clock_copy_time_string(char *buffer, size_t size);
