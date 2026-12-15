/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/app_timer.h>
#include <pebble/graphics/timer.h>

GraphicsTimer *graphics_timer_register(uint32_t timeout_ms, GraphicsTimerCallback callback,
                                       void *data) {
  return (GraphicsTimer *)app_timer_register(timeout_ms, callback, data);
}

bool graphics_timer_reschedule(GraphicsTimer *timer, uint32_t timeout_ms) {
  return app_timer_reschedule((AppTimer *)timer, timeout_ms);
}

void graphics_timer_cancel(GraphicsTimer *timer) {
  app_timer_cancel((AppTimer *)timer);
}
