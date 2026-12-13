/* SPDX-FileCopyrightText: 2025 Elad Dvash */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pebble/applib/app.h>
#include <pebble/graphics/ui/action_toggle.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/light.h>
#include <pebble/shell/prefs.h>

static bool prv_get_state(void *context) {
  return backlight_is_enabled();
}

static void prv_set_state(bool enabled, void *context) {
  if (enabled != backlight_is_enabled()) {
    light_toggle_enabled();
  }
}

static const ActionToggleImpl s_backlight_state_action_toggle_impl = {
  .window_name = "Backlight Toggle",
  .prompt_icon = RESOURCE_ID_BACKLIGHT,
  .result_icon = RESOURCE_ID_BACKLIGHT,
  .prompt_enable_message = pbl_i18n_noop("Turn On Backlight?"),
  .prompt_disable_message = pbl_i18n_noop("Turn Off Backlight?"),
  .result_enable_message = pbl_i18n_noop("Backlight On"),
  .result_disable_message = pbl_i18n_noop("Backlight Off"),
  .callbacks = {
    .get_state = prv_get_state,
    .set_state = prv_set_state,
  },
};

static void prv_main(void) {
  action_toggle_push(&(ActionToggleConfig){
    .impl = &s_backlight_state_action_toggle_impl,
    .set_exit_reason = true,
  });
  app_event_loop();
}

const PebbleProcessMd *backlight_state_toggle_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common =
        {
          .main_func = &prv_main,
          .uuid =
              {0xd0, 0xf1, 0x2e, 0x6c, 0x97, 0xeb, 0x22, 0x87, 0xa2, 0xf5, 0x11, 0x5d, 0xfa, 0xA1,
               0xd1, 0x68},
          .visibility = ProcessVisibilityQuickLaunch,
        },
    /// The Quick Launch action that toggles the backlight.
    .name = pbl_i18n_noop("Toggle Backlight"),
  };
  return &s_app_info.common;
}
