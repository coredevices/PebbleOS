/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/input.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/shell/prefs_syscalls.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK bool graphics_input_buttons_on_left(bool follows_orientation) {
#ifdef CONFIG_ORIENTATION_MANAGER
  if (!sys_display_orientation_is_left()) {
    return false;
  }
  const PebbleTask task = pebble_task_get_current();
  if (task != PebbleTask_App && task != PebbleTask_Worker) {
    return true;
  }
  if (sys_process_manager_get_current_process_sdk_type() == ProcessAppSDKType_System) {
    return true;
  }
  return follows_orientation;
#else
  return false;
#endif
}
