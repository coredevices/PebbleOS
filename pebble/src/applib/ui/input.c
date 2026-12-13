/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/input.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/shell/prefs_syscalls.h>
#include <pebble/syscall/syscall.h>

bool graphics_input_buttons_on_left(bool follows_orientation) {
#ifdef CONFIG_ORIENTATION_MANAGER
  if (!sys_display_orientation_is_left()) {
    return false;
  }
  // System and kernel UI always follow orientation; third-party widgets only when opted in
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

void graphics_input_set_action_bar(const GRect *frame, uint8_t icon_mask) {
#ifdef CONFIG_TOUCH
  sys_touch_set_action_bar(frame, icon_mask);
#endif
}

bool graphics_input_touch_nav_enabled(void) {
#ifdef CONFIG_TOUCH
  // System nav covers the kernel and participating apps; app nav covers an opted-in app riding
  // the master preference alone
  return sys_touch_nav_enabled() || sys_touch_app_nav_active();
#else
  return false;
#endif
}
