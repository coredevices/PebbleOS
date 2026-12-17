/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/animation/private.h>
#include <pebble/services/animation_service.h>

void animation_timer_schedule(uint32_t ms) {
  animation_service_timer_schedule(ms);
}

void animation_timer_event_received(void) {
  animation_service_timer_event_received();
}
