/* SPDX-FileCopyrightText: 2026 Eyal Leifenberg */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/notification_service.h>
#include <pebble/observers/observers.h>

typedef struct NotificationServiceState {
  NotificationCountHandler handler;
  struct observer observer;
} NotificationServiceState;

void notification_service_state_init(NotificationServiceState *state);
