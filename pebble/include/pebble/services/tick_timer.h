/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/core/pebble_tasks.h>
#include <pebble/observers/observers.h>

/**
 * @defgroup services_tick_timer Tick timer
 * @ingroup services
 * @brief Source of the clock ticks.
 *
 * Ticks are only generated while a task observes @ref tick_timer_observers: every second while a
 * task asked for @c SECOND_UNIT through sys_tick_timer_subscribe(), every minute otherwise.
 * @{
 */

/** @brief Notified with the tick time, in seconds since the epoch, as the data. */
OBSERVERS_DECLARE(tick_timer_observers);

/** @brief Notify a tick now, as when the time format changes. */
void tick_timer_notify(void);

/**
 * @brief Add a tick subscriber; called when a task starts observing.
 *
 * @param task Subscribing task.
 */
void tick_timer_add_subscriber(PebbleTask task);

/**
 * @brief Remove a tick subscriber; called when a task stops observing.
 *
 * @param task Subscribing task.
 */
void tick_timer_remove_subscriber(PebbleTask task);

/** @} */
