/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pebble/applib/health_service.h>
#include <pebble/observers/observers.h>

/**
 * @defgroup services_health_events Health events
 * @ingroup services
 * @brief Health events, from the activity and heart rate services to the health service.
 *
 * health_events_notify() keeps each event in a small ring and notifies @ref health_event_observers
 * with its identifier, which observers pass to sys_health_events_get() to read it, in order. Apps
 * and workers without health permission read nothing.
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
OBSERVERS_DECLARE(health_event_observers);

/**
 * @brief Notify a health event to every task.
 *
 * Can be called from any task.
 *
 * @param event Event.
 */
void health_events_notify(const struct health_event *event);

/**
 * @brief Read a health event.
 *
 * @param id Identifier the observer was notified with.
 * @param[out] event Event.
 * @return false if the event is not for the calling task, or was overwritten by newer ones.
 */
bool sys_health_events_get(void *id, struct health_event *event);

/** @brief Notify a significant update to the calling task only. */
void sys_health_events_significant_update(void);

/** @} */
