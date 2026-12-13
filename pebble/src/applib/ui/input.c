/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/ui/vibes_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/input.h>
#include <pebble/process_management/app_install_types.h>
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

bool graphics_input_can_handle_back_long_click(void) {
  // Only system apps may: users who unintentionally hold the button too long would otherwise
  // force-quit third-party apps
  return !app_install_id_from_app_db(sys_process_manager_get_current_process_id());
}

// Effects answering touch gestures, never buttons, while the user has them enabled
#define TOUCH_HAPTICS_PULL_SCALE   18
#define TOUCH_HAPTICS_PULL_HOLD_MS 70

void graphics_input_haptic(GraphicsHaptic haptic) {
  switch (haptic) {
    case GraphicsHaptic_Thud:
      vibes_play_effect(VibeEffect_Thud);
      break;
    case GraphicsHaptic_TouchTick:
      if (sys_touch_haptics_is_enabled()) {
        vibes_play_effect(VibeEffect_Tick);
      }
      break;
    case GraphicsHaptic_TouchPull:
      if (sys_touch_haptics_is_enabled()) {
        vibes_hold(TOUCH_HAPTICS_PULL_HOLD_MS, TOUCH_HAPTICS_PULL_SCALE);
      }
      break;
  }
}
