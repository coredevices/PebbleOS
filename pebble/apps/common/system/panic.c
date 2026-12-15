/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/logging/logging.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/shell/system_app_state_machine.h>
#include <pebble/system/panic.h>
#include <pebble/ui/modals/modal_manager.h>

static uint32_t s_current_error = 0;

void launcher_panic(uint32_t error_code) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  s_current_error = error_code;

  PBL_LOG_ERR("!!!SAD WATCH 0x%" PRIX32 " SAD WATCH!!!", error_code);

  if (modal_manager_get_top_window()) {
    modal_manager_pop_all();
  }

  modal_manager_set_min_priority(ModalPriorityMax);

  system_app_state_machine_panic();
}

uint32_t launcher_panic_get_current_error(void) {
  return s_current_error;
}
