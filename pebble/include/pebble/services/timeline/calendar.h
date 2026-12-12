/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "event.h"

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_timeline_calendar Calendar events
 * @ingroup services_timeline
 * @brief Tracks whether a calendar event is ongoing.
 *
 * Publishes on @ref calendar_chan when it updates whether one or more calendar events (non
 * all-day calendar pins) are ongoing. Not every event start or end is published, but
 * every transition does.
 * @{
 */

/** @brief Published, with no data, when calendar_event_is_ongoing() may have changed. */
PBL_WIRE_CHANNEL_DECLARE(calendar_chan);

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
