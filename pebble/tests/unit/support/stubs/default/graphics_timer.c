/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/app_timer.h>
#include <pebble/graphics/timer.h>

PBL_WEAK GraphicsTimer *graphics_timer_register(uint32_t timeout_ms, GraphicsTimerCallback callback,
                                                void *data) {
  return (GraphicsTimer *)app_timer_register(timeout_ms, callback, data);
}

PBL_WEAK bool graphics_timer_reschedule(GraphicsTimer *timer, uint32_t timeout_ms) {
  return app_timer_reschedule((AppTimer *)timer, timeout_ms);
}

PBL_WEAK void graphics_timer_cancel(GraphicsTimer *timer) {
  app_timer_cancel((AppTimer *)timer);
}
