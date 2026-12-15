/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include <pbl/util/uuid.h>
#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

struct pbl_delayed_work;
struct PebbleProcessMd;

/**
 * @defgroup services_wakeup Wakeup
 * @ingroup services
 * @brief Scheduled app launches.
 *
 * Kernel side of the app wakeup API. Events are stored in the "wakeup" settings file and the
 * next one is scheduled with delayed work. When an event fires, its app is launched with
 * @c APP_LAUNCH_WAKEUP, or notifies @ref wakeup_chan if already running. Events missed
 * while the watch was off can be reported with a popup.
 * @{
 */

/**
 * @brief Time reserved around each event, in seconds, in which the same app can't schedule
 * another event.
 */
#define WAKEUP_EVENT_WINDOW 60
/** @brief Maximum number of events per app. */
#define MAX_WAKEUP_EVENTS_PER_APP 8
/**
 * @brief Minimum gap, in seconds, between events of different apps scheduled close together,
 * and between events caught up after a time change or after the service was disabled (e.g. low
 * power mode).
 */
#define WAKEUP_CATCHUP_WINDOW (WAKEUP_EVENT_WINDOW / 2)

/** @brief WakeupId is an identifier for a wakeup event */
typedef int32_t WakeupId;

/** @brief Wakeup event passed to the app it launches. */
typedef struct {
  /** Event identifier. */
  WakeupId wakeup_id;
  /** Reason given by the app when scheduling the event. */
  int32_t wakeup_reason;
} WakeupInfo;

/**
 * @brief Initialize the service.
 *
 * Deletes expired events, shows a popup for apps that missed an event while the watch was off
 * and asked to be notified, and schedules the next event.
 */
void wakeup_init(void);

/** @brief Notified, with no data, when a wakeup of the running app fires. */
PBL_WIRE_CHANNEL_DECLARE(wakeup_chan);

/**
 * @brief Get the last wakeup that fired for the running app.
 *
 * @param[out] info Wakeup, zeroed unless the caller is the app it fired for.
 */
void sys_wakeup_get_fired(WakeupInfo *info);

/**
 * @brief Get the last wakeup that fired for the running app.
 *
 * @param task Task asking.
 * @param[out] info Wakeup, zeroed unless @p task is the app it fired for.
 */
void wakeup_get_fired(PebbleTask task, WakeupInfo *info);

/**
 * @brief Schedule a wakeup event for a process.
 *
 * @param md Process scheduling the event; apps built before UTC support give local time.
 * @param timestamp When the event fires.
 * @param reason Value passed back to the app when the event fires.
 * @param notify_if_missed Show a popup if the event is missed while the watch is off.
 * @return Event identifier, -EINVAL for a past event, -ERANGE if the app has an event within
 *         @ref WAKEUP_EVENT_WINDOW, -EDQUOT if it has @ref MAX_WAKEUP_EVENTS_PER_APP events, or
 *         another negative errno.
 */
WakeupId wakeup_add_event(const struct PebbleProcessMd *md, time_t timestamp, int32_t reason,
                          bool notify_if_missed);

/**
 * @brief Delete a wakeup event of an app.
 *
 * @param uuid App owning the event.
 * @param wakeup_id Event identifier.
 * @return 0, or -ENOENT if the app has no such event.
 */
int wakeup_delete_event(const Uuid *uuid, WakeupId wakeup_id);

/**
 * @brief Delete all wakeup events of an app.
 *
 * @param uuid App owning the events.
 */
void wakeup_delete_all_events(const Uuid *uuid);

/**
 * @brief Get when a wakeup event of a process fires.
 *
 * @param md Process owning the event; apps built before UTC support get local time.
 * @param wakeup_id Event identifier.
 * @return Time of the event, -ENOENT if the process has no such event, or another negative errno.
 */
time_t wakeup_get_event_time(const struct PebbleProcessMd *md, WakeupId wakeup_id);

/**
 * @brief Enable or disable the service.
 *
 * While disabled no event fires; pending ones are caught up when re-enabled.
 *
 * @param enabled True to enable.
 */
void wakeup_enable(bool enabled);

/**
 * @brief Get the timer used to schedule events, for tests.
 *
 * @return Delayed work item.
 */
struct pbl_delayed_work *wakeup_get_current(void);

/**
 * @brief Get the next scheduled event, for tests.
 *
 * @return Event identifier.
 */
WakeupId wakeup_get_next_scheduled(void);

/**
 * @brief Handle a significant time change (over 15 s, timezone or DST).
 *
 * Deletes past events, shows missed event popups and reschedules, on SysWorkq.
 */
void wakeup_handle_significant_clock_change(void);

/**
 * @brief Handle any time change, including small RTC calibrations.
 *
 * Reschedules the next event without deleting events or showing popups.
 */
void wakeup_handle_clock_change(void);

/** @} */
