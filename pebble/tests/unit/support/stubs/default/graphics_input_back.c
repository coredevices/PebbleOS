/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/input.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK bool graphics_input_can_handle_back_long_click(void) {
  return !app_install_id_from_app_db(sys_process_manager_get_current_process_id());
}
