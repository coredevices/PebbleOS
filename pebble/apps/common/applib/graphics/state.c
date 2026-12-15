/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/fatal.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/graphics/state.h>
#include <pebble/process_state/app_state/app_state.h>

GraphicsState *graphics_get_state(void) {
  switch (pebble_task_get_current()) {
    case PebbleTask_App:
      return app_state_get_graphics_state();
    case PebbleTask_Main:
      return system_applib_get_graphics_state();
    default:
      pbl_panic();
  }
}
