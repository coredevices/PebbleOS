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
 * An event sent for a service index is posted to the app and the worker whose UUID is the one of
 * the service, which take it back through sys_plugin_service_take().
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
 * @brief Send an event to the app and worker of a plugin service.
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
 * @brief Forget the indexes and pending events of a process, as it exits.
 *
 * @param task Task of the process.
 */
void plugin_service_clear_task(PebbleTask task);

/** @} */
