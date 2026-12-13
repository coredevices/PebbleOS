/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pebble/applib/app.h>
#include <pebble/graphics/ui/action_toggle.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/bluetooth/bluetooth_ctl.h>

static bool prv_get_state(void *context) {
  return bt_ctl_is_airplane_mode_on();
}

static void prv_set_state(bool enabled, void *context) {
  bt_ctl_set_airplane_mode_async(!bt_ctl_is_airplane_mode_on());
}

static const ActionToggleImpl s_airplane_mode_action_toggle_impl = {
  .window_name = "Airplane Mode Toggle",
  .prompt_icon = RESOURCE_ID_AIRPLANE,
  .result_icon = RESOURCE_ID_AIRPLANE,
  .disable_icon = RESOURCE_ID_AIRPLANE_LANDING,
  // Toggling airplane mode involves locks which can block animation, don't animate
  .result_icon_static = true,
  .prompt_enable_message = pbl_i18n_noop("Turn On Airplane Mode?"),
  .prompt_disable_message = pbl_i18n_noop("Turn Off Airplane Mode?"),
  .result_enable_message = pbl_i18n_noop("Airplane Mode\nOn"),
  .result_disable_message = pbl_i18n_noop("Airplane Mode\nOff"),
  .callbacks = {
    .get_state = prv_get_state,
    .set_state = prv_set_state,
  },
};

static void prv_main(void) {
  action_toggle_push(&(ActionToggleConfig){
    .impl = &s_airplane_mode_action_toggle_impl,
    .set_exit_reason = true,
  });
  app_event_loop();
}

const PebbleProcessMd *airplane_mode_toggle_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common =
        {
          .main_func = &prv_main,
          .uuid =
              {0x88, 0xc2, 0x8c, 0x12, 0x7f, 0x81, 0x42, 0xdb, 0xaa, 0xa6, 0x14, 0xcc, 0xef, 0x6f,
               0x27, 0xe5},
          .visibility = ProcessVisibilityQuickLaunch,
        },
    /// The Quick Launch action that toggles Airplane Mode.
    .name = pbl_i18n_noop("Toggle Airplane Mode"),
  };
  return &s_app_info.common;
}
