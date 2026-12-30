/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/window.h>

// As the application's, through what tests override
bool window_manager_is_app_window(Window *window);
bool sys_app_is_watchface(void);
void compositor_transition_cancel(void);

PBL_WEAK void window_manager_window_will_push(Window *window) {
  if (window_manager_is_app_window(window) && sys_app_is_watchface()) {
    window_set_fullscreen(window, true);
  }
}

PBL_WEAK void window_manager_window_removed_in_transition(Window *window) {
  if (!window_manager_is_app_window(window)) {
    compositor_transition_cancel();
  }
}
