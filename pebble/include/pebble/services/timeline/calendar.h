/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "event.h"

#include <pebble/observers/observers.h>

/**
 * @defgroup services_timeline_calendar Calendar events
 * @ingroup services_timeline
 * @brief Tracks whether a calendar event is ongoing.
 *
 * Notifies @ref calendar_observers when it updates whether one or more calendar events (non
 * all-day calendar pins) are ongoing. Not every event start or end produces a notification, but
 * every transition does.
 * @{
 */

/** @brief Notified, with no data, when calendar_event_is_ongoing() may have changed. */
OBSERVERS_DECLARE(calendar_observers);

/**
 * @brief Get the timeline event service callbacks of the calendar.
 *
 * @return Callbacks.
 */
const TimelineEventImpl *calendar_get_event_service(void);

/**
 * @brief Check whether a calendar event is ongoing, for smart Do Not Disturb.
 *
 * @return true if one is ongoing.
 */
bool calendar_event_is_ongoing(void);

/** @} */
