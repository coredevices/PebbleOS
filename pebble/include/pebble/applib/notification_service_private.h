/* SPDX-FileCopyrightText: 2026 Eyal Leifenberg */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/notification_service.h>
#include <pebble/core/pebble_tasks.h>

typedef struct NotificationServiceState {
  NotificationCountHandler handler;
  struct pbl_wire_subscriber subscriber;
} NotificationServiceState;

void notification_service_state_init(NotificationServiceState *state);
