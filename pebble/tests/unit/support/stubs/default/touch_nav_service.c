/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/touch/touch_nav_service.h>

struct TouchNavState *app_state_get_touch_nav_state(void);
struct TouchNavState *modal_manager_get_touch_nav_state(void);

// As the service's, through what tests override
PBL_WEAK struct TouchNavState *touch_nav_get_current_state(void) {
  switch (pebble_task_get_current()) {
    case PebbleTask_App:
      return app_state_get_touch_nav_state();
    case PebbleTask_Main:
      return modal_manager_get_touch_nav_state();
    default:
      return nullptr;
  }
}
