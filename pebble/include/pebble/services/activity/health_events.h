/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/applib/health_service.h>
#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_health_events Health events
 * @ingroup services
 * @brief Health events, from the activity and heart rate services to the health service.
 *
 * health_events_notify() keeps each event in a small ring and notifies @ref health_event_chan
 * with its identifier, which subscribers pass to sys_health_events_get() to read it, in order. Apps
 * and workers without health permission read nothing. A subscriber running late finds its event
 * overwritten, and has to read again what it keeps of the health data.
 * @{
 */

/** @brief Health event. */
struct health_event {
  /** Type. */
  HealthEventType type;
  /** Data, as the type tells. */
  HealthEventData data;
};

/** @brief Health events. Data: the identifier of the event, for sys_health_events_get(). */
PBL_WIRE_CHANNEL_DECLARE(health_event_chan);

/**
 * @brief Notify a health event.
 *
 * Can be called from any task.
 *
 * @param event Event.
 */
void health_events_notify(const struct health_event *event);

/**
 * @brief Read a health event, without checking the health permission.
 *
 * @param id Identifier the subscriber was notified with.
 * @param[out] event Event, left untouched on failure.
 * @retval 0 The event was read.
 * @retval -ENOENT The event was overwritten by newer ones.
 */
int health_events_get(uint32_t id, struct health_event *event);

/**
 * @brief Read a health event.
 *
 * @param id Identifier the subscriber was notified with.
 * @param[out] event Event, left untouched on failure.
 * @retval 0 The event was read.
 * @retval -ENOENT The event was overwritten by newer ones.
 * @retval -EPERM The calling task has no health permission.
 */
int sys_health_events_get(void *id, struct health_event *event);

/** @} */
