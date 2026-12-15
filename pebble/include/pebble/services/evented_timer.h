/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_evented_timer Evented timers
 * @ingroup services
 * @brief Timers whose callbacks run on the registering task's event loop.
 *
 * Callbacks run as events on the task that registered the timer (Main, App or Worker), so
 * they need no locking against the rest of that task's code. Timers are backed by delayed work;
 * when they fire, a callback event is posted to the owning task. A one-shot timer is freed right
 * before its callback runs.
 *
 * @code{.c}
 * static EventedTimerID s_timer = EVENTED_TIMER_INVALID_ID;
 *
 * static void prv_timeout(void *data) {
 *   s_timer = EVENTED_TIMER_INVALID_ID;
 *   // runs on the task that registered the timer
 * }
 *
 * // Start, or push back if already running.
 * s_timer = evented_timer_register_or_reschedule(s_timer, 500, prv_timeout, NULL);
 *
 * // Stop it.
 * evented_timer_cancel(s_timer);
 * s_timer = EVENTED_TIMER_INVALID_ID;
 * @endcode
 * @{
 */

/** @brief Evented timer handle. */
typedef uintptr_t EventedTimerID;
/** @brief Invalid timer handle. */
#define EVENTED_TIMER_INVALID_ID 0

/**
 * @brief Timer callback, run on the task that registered the timer.
 *
 * @param data Data given when registering the timer.
 */
typedef void (*EventedTimerCallback)(void *data);

/**
 * @brief Cancel all timers of a task, without calling their callbacks.
 *
 * Called by the kernel on Main when a process exits.
 *
 * @param task Task whose timers are cancelled.
 */
void evented_timer_clear_process_timers(PebbleTask task);

/**
 * @brief Start a timer.
 *
 * Must be called from Main, App or Worker.
 *
 * @param timeout_ms Delay in milliseconds; 0 is treated as 1.
 * @param repeating true to fire every @p timeout_ms until cancelled.
 * @param callback Callback to run.
 * @param callback_data Data passed to @p callback.
 * @return Timer handle, or @ref EVENTED_TIMER_INVALID_ID if an app or worker already has
 *         CONFIG_SERVICE_EVENTED_TIMER_MAX_PER_PROCESS timers or the kernel heap is out of memory.
 */
EventedTimerID evented_timer_register(uint32_t timeout_ms, bool repeating,
                                      EventedTimerCallback callback, void *callback_data);

/**
 * @brief Restart a pending timer with a new timeout.
 *
 * Must be called from the task that registered the timer.
 *
 * @param timer Timer to reschedule.
 * @param new_timeout_ms New delay in milliseconds, from now; 0 is treated as 1.
 * @return true on success, false if the timer does not exist or has already fired.
 */
bool evented_timer_reschedule(EventedTimerID timer, uint32_t new_timeout_ms);

/**
 * @brief Reschedule a timer, or register a new one-shot timer if that is not possible.
 *
 * @param timer_id Timer to reschedule, or @ref EVENTED_TIMER_INVALID_ID.
 * @param timeout_ms Delay in milliseconds.
 * @param callback Callback of the new timer.
 * @param data Data passed to @p callback by the new timer.
 * @return @p timer_id if it was rescheduled, else the handle of the new timer.
 */
EventedTimerID evented_timer_register_or_reschedule(EventedTimerID timer_id, uint32_t timeout_ms,
                                                    EventedTimerCallback callback, void *data);

/**
 * @brief Cancel a timer.
 *
 * The callback will not run, even if the timer has already fired. No-op if @p timer is
 * @ref EVENTED_TIMER_INVALID_ID or no longer exists.
 *
 * @param timer Timer to cancel.
 */
void evented_timer_cancel(EventedTimerID timer);

/**
 * @brief Check whether a timer exists.
 *
 * @param timer Timer to check.
 * @return true if the timer is pending or its callback has not run yet.
 */
bool evented_timer_exists(EventedTimerID timer);

/**
 * @brief Check whether a timer belongs to the current task.
 *
 * @param timer Timer to check.
 * @return true if the timer exists and was registered by the current task.
 */
bool evented_timer_is_current_task(EventedTimerID timer);

/**
 * @brief Take the callback of a fired timer, on the task it was registered from.
 *
 * Releases the timer unless it repeats.
 *
 * @param timer Timer.
 * @param[out] out_cb Callback, or NULL if the timer no longer exists.
 * @param[out] out_cb_data Callback data, left untouched if @p out_cb is NULL.
 */
void evented_timer_consume(EventedTimerID timer, EventedTimerCallback *out_cb, void **out_cb_data);

/**
 * @brief As evented_timer_consume(), for a timer registered by @p task only.
 *
 * @param timer Timer.
 * @param task Task the timer must belong to.
 * @param[out] out_cb Callback, or NULL if the timer no longer exists or belongs to another task.
 * @param[out] out_cb_data Callback data, left untouched if @p out_cb is NULL.
 */
void evented_timer_consume_for_task(EventedTimerID timer, PebbleTask task,
                                    EventedTimerCallback *out_cb, void **out_cb_data);

/** @brief Forget all timers, without freeing them. Only for unit tests. */
void evented_timer_reset(void);

/**
 * @brief Get the callback data of a timer.
 *
 * @param timer Timer.
 * @return Data given when registering the timer, or NULL if the timer does not exist.
 */
void *evented_timer_get_data(EventedTimerID timer);

/** @} */
