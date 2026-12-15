/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_tick_timer Tick timer
 * @ingroup services
 * @brief Source of the clock ticks.
 *
 * Ticks are only generated while a task subscribes to @ref tick_timer_chan: every second while a
 * task asked for @c SECOND_UNIT through sys_tick_timer_subscribe(), every minute otherwise.
 * @{
 */

/** @brief Published with the tick time, in seconds since the epoch, as the data. */
PBL_WIRE_CHANNEL_DECLARE(tick_timer_chan);

/** @brief Publish a tick now, as when the time format changes. */
void tick_timer_notify(void);

/**
 * @brief Add a tick subscriber; called when a task subscribes to @ref tick_timer_chan.
 *
 * @param task Subscribing task.
 */
void tick_timer_add_subscriber(PebbleTask task);

/**
 * @brief Remove a tick subscriber; called when a task has no subscribers of @ref tick_timer_chan
 * left.
 *
 * The seconds request of the task stays: it is dropped with sys_tick_timer_unsubscribe() or
 * tick_timer_process_cleanup().
 *
 * @param task Subscribing task.
 */
void tick_timer_remove_subscriber(PebbleTask task);

/**
 * @brief Set whether a task asks for ticks every second.
 *
 * @param task Task asking.
 * @param second_ticks True for ticks every second, false for every minute.
 */
void tick_timer_set_second_ticks(PebbleTask task, bool second_ticks);

/**
 * @brief Drop the seconds request an exiting app or worker left behind.
 *
 * @param task Task that exited.
 */
void tick_timer_process_cleanup(PebbleTask task);

/** @} */
