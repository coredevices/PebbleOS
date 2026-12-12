/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/observers/observers.h>

struct pbl_delayed_work;

/**
 * @defgroup services_wakeup Wakeup
 * @ingroup services
 * @brief Scheduled app launches.
 *
 * Kernel side of the app wakeup API. Events are stored in the "wakeup" settings file and the
 * next one is scheduled with delayed work. When an event fires, its app is launched with
 * @c APP_LAUNCH_WAKEUP, or notifies @ref wakeup_observers if already running. Events missed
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
OBSERVERS_DECLARE(wakeup_observers);

/**
 * @brief Get the last wakeup that fired for the running app.
 *
 * @param[out] info Wakeup.
 */
void sys_wakeup_get_fired(WakeupInfo *info);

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
 * @brief Convert events scheduled in local time to UTC after the timezone was set.
 *
 * @param utc_diff Local time minus UTC, in seconds.
 */
void wakeup_migrate_timezone(int utc_diff);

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
