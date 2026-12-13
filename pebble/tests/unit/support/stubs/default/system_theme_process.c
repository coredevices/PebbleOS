/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/dark_mode_service.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK bool system_theme_uses_preferred_content_size(void) {
  return (pebble_task_get_current() != PebbleTask_App) ||
         app_install_id_from_system(sys_process_manager_get_current_process_id());
}

PBL_WEAK bool system_theme_is_dark_for_process(void) {
  return system_theme_is_system_ui() ? system_theme_is_dark_mode() : dark_mode_service_peek();
}

PBL_WEAK bool system_theme_get_menu_scroll_wrap_around(void) {
#ifdef CONFIG_SHELL_PREFS
  return system_theme_is_system_ui() && shell_prefs_get_menu_scroll_wrap_around_enable();
#else
  return false;
#endif
}
