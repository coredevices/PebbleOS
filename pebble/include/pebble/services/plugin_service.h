/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/util/uuid.h>

#include <pebble/applib/plugin_service.h>
#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_plugin_service Plugin service
 * @ingroup services
 * @brief Events between the app and the worker of the same app.
 *
 * An event sent for a service index is posted to the app and the worker that subscribed to it
 * and whose UUID is the one of the service, which take it back through sys_plugin_service_take().
 * An event is dropped if its process has too many left to take.
 * @{
 */

/**
 * @brief Get the index of a plugin service, registering it if needed.
 *
 * @param uuid UUID of the service, or NULL for the one of the current process; unprivileged
 *             callers can only use their own.
 * @return Non-negative index, or -1 on error.
 */
int16_t sys_plugin_service_get_index(const Uuid *uuid);

/**
 * @brief Subscribe the calling process to the events of a plugin service, or unsubscribe it.
 *
 * @param index Index of the service; unprivileged callers can only use their own.
 * @param subscribe true to subscribe, false to unsubscribe.
 */
void sys_plugin_service_subscribe(uint16_t index, bool subscribe);

/**
 * @brief Send an event to the subscribed app and worker of a plugin service.
 *
 * @param index Index of the service; unprivileged callers can only use their own.
 * @param type Event type.
 * @param data Event data.
 */
void sys_plugin_service_send(uint16_t index, uint8_t type, const PluginEventData *data);

/**
 * @brief Take an event posted to the calling process.
 *
 * @param token Token the event was posted with.
 * @param[out] index Index of the service.
 * @param[out] type Event type.
 * @param[out] data Event data.
 * @return false if @p token is not an event pending for the calling process.
 */
bool sys_plugin_service_take(void *token, uint16_t *index, uint8_t *type, PluginEventData *data);

/**
 * @brief Get the index of a plugin service for a task, registering it if needed.
 *
 * @param uuid UUID of the service, or NULL for the one of the current process.
 * @param task Task that holds the index from then on.
 * @return Non-negative index, or -1 if there are too many services.
 */
int16_t plugin_service_get_index(const Uuid *uuid, PebbleTask task);

/**
 * @brief Check whether a UUID is the one of the current process.
 *
 * @param uuid UUID.
 * @return true if @p uuid is the UUID of the current process.
 */
bool plugin_service_is_own_uuid(const Uuid *uuid);

/**
 * @brief Check whether an index is the one of the service of the current process.
 *
 * @param index Index of the service.
 * @param task Task that holds the index of the current process from then on.
 * @return true if @p index is the index of the current process.
 */
bool plugin_service_owns_index(uint16_t index, PebbleTask task);

/**
 * @brief Subscribe a task to the events of a plugin service, or unsubscribe it.
 *
 * @param index Index of the service.
 * @param task Task.
 * @param subscribe true to subscribe, false to unsubscribe.
 */
void plugin_service_set_subscribed(uint16_t index, PebbleTask task, bool subscribe);

/**
 * @brief Send an event to the subscribed app and worker of a plugin service.
 *
 * @param index Index of the service.
 * @param type Event type.
 * @param data Event data.
 */
void plugin_service_post_event(uint16_t index, uint8_t type, const PluginEventData *data);

/**
 * @brief Take an event posted to a task.
 *
 * @param token Token the event was posted with.
 * @param task Task taking the event.
 * @param[out] index Index of the service.
 * @param[out] type Event type.
 * @param[out] data Event data.
 * @return false if @p token is not an event pending for @p task.
 */
bool plugin_service_take_event(void *token, PebbleTask task, uint16_t *index, uint8_t *type,
                               PluginEventData *data);

/**
 * @brief Forget the indexes, subscriptions and pending events of a process, as it exits.
 *
 * @param task Task of the process.
 */
void plugin_service_clear_task(PebbleTask task);

/** @} */
