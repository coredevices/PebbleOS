/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/core/events.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/shell/system_shell.h>

const CompositorTransition *shell_get_close_compositor_animation(AppInstallId current_app_id,
                                                                 AppInstallId next_app_id) {
  return nullptr;
}

const CompositorTransition *shell_get_open_compositor_animation(AppInstallId current_app_id,
                                                                AppInstallId next_app_id,
                                                                const LaunchConfigCommon *config) {
  return nullptr;
}
