/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <logging/logging_private.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/applib/battery_state_service_private.h>
#include <pebble/applib/compass_service_private.h>
#include <pebble/applib/connection_service_private.h>
#include <pebble/applib/tick_timer_service_private.h>
#include <pebble/applib/touch_service_private.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/graphics/state.h>

void system_applib_init(void);

GraphicsState *system_applib_get_graphics_state(void);
AnimationState *system_applib_get_animation_state(void);

LogState *system_applib_get_log_state(void);

void system_applib_release_log_state(LogState *state);

CompassServiceConfig **system_applib_get_compass_config(void);

EventServiceInfo *system_applib_get_event_service_state(void);

TickTimerServiceState *system_applib_get_tick_timer_service_state(void);

TouchServiceState *system_applib_get_touch_service_state(void);

ConnectionServiceState *system_applib_get_connection_service_state(void);

BatteryStateServiceState *system_applib_get_battery_state_service_state(void);
