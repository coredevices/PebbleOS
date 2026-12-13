/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pebble/applib/app.h>
#include <pebble/graphics/ui/action_toggle.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/shell/prefs.h>

static bool prv_get_state(void *context) {
  return touch_is_globally_enabled();
}

static void prv_set_state(bool enabled, void *context) {
  touch_set_globally_enabled(enabled);
}

static const ActionToggleImpl s_touch_action_toggle_impl = {
  .window_name = "Touch Toggle",
  .prompt_icon = RESOURCE_ID_TOUCH,
  .result_icon = RESOURCE_ID_TOUCH,
  .prompt_enable_message = pbl_i18n_noop("Turn On Touch?"),
  .prompt_disable_message = pbl_i18n_noop("Turn Off Touch?"),
  .result_enable_message = pbl_i18n_noop("Touch On"),
  .result_disable_message = pbl_i18n_noop("Touch Off"),
  .callbacks = {
    .get_state = prv_get_state,
    .set_state = prv_set_state,
  },
};

static void prv_main(void) {
  action_toggle_push(&(ActionToggleConfig){
    .impl = &s_touch_action_toggle_impl,
    .set_exit_reason = true,
  });
  app_event_loop();
}

const PebbleProcessMd *touch_toggle_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common =
        {
          .main_func = &prv_main,
          .uuid =
              {0x5c, 0xc5, 0xa4, 0xe8, 0x15, 0x0d, 0x4e, 0xc3, 0x9a, 0xfc, 0x96, 0x5e, 0x3f, 0xde,
               0xc3, 0xc3},
          .visibility = ProcessVisibilityQuickLaunch,
        },
    /// The Quick Launch action that turns the touchscreen on or off.
    .name = pbl_i18n_noop("Toggle Touch"),
  };
  return &s_app_info.common;
}
