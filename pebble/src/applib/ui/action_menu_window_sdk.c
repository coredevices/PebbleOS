/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/ui/action_menu_window.h>
#include <pebble/process_state/app_state/app_state.h>

ActionMenu *app_action_menu_open(ActionMenuConfig *config) {
  return action_menu_open(app_state_get_window_stack(), config);
}
