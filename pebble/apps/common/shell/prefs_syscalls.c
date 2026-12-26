/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <pebble/syscalls.h>

PBL_SYSCALL(bool, sys_shell_prefs_get_menu_scroll_wrap_around_enable) {
  return shell_prefs_get_menu_scroll_wrap_around_enable();
}

PBL_SYSCALL(UnitsDistance, sys_shell_prefs_get_units_distance) {
  return shell_prefs_get_units_distance();
}

PBL_SYSCALL(bool, sys_touch_haptics_is_enabled) {
  return touch_haptics_is_enabled();
}

#ifdef CONFIG_ORIENTATION_MANAGER
PBL_SYSCALL(bool, sys_display_orientation_is_left) {
  return display_orientation_is_left();
}
#endif
