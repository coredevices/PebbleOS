/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/apps/core/panic_window.h>
#include <pebble/apps/prf/recovery_first_use/recovery_first_use.h>
#include <pebble/apps/system_app_ids.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/shell/system_app_state_machine.h>
#include <pebble/system/panic.h>

const PebbleProcessMd *system_app_state_machine_system_start(void) {
  if (launcher_panic_get_current_error() != 0) {
    return panic_app_get_app_info();
  }

  return recovery_first_use_app_get_app_info();
}

AppInstallId system_app_state_machine_get_last_registered_app(void) {
  return APP_ID_RECOVERY_FIRST_USE;
}

const PebbleProcessMd *system_app_state_machine_get_default_app(void) {
  return recovery_first_use_app_get_app_info();
}

void system_app_state_machine_register_app_launch(AppInstallId app_id) {
}

void system_app_state_machine_panic(void) {
  if (app_manager_is_first_app_launched()) {
    app_manager_launch_new_app(&(AppLaunchConfig){
      .md = panic_app_get_app_info(),
    });
  }
}
