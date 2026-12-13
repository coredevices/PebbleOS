/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pebble/applib/app.h>
#include <pebble/graphics/ui/action_toggle.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/shell/prefs.h>

static bool prv_get_state(void *context) {
  return backlight_is_motion_enabled();
}

static void prv_set_state(bool enabled, void *context) {
  backlight_set_motion_enabled(enabled);
}

static const ActionToggleImpl s_motion_backlight_action_toggle_impl = {
  .window_name = "Motion Backlight Toggle",
  .prompt_icon = RESOURCE_ID_BACKLIGHT,
  .result_icon = RESOURCE_ID_BACKLIGHT,
  .prompt_enable_message = pbl_i18n_noop("Turn On Motion Backlight?"),
  .prompt_disable_message = pbl_i18n_noop("Turn Off Motion Backlight?"),
  .result_enable_message = pbl_i18n_noop("Motion\nBacklight On"),
  .result_disable_message = pbl_i18n_noop("Motion\nBacklight Off"),
  .callbacks = {
    .get_state = prv_get_state,
    .set_state = prv_set_state,
  },
};

static void prv_main(void) {
  action_toggle_push(&(ActionToggleConfig){
    .impl = &s_motion_backlight_action_toggle_impl,
    .set_exit_reason = true,
  });
  app_event_loop();
}

const PebbleProcessMd *motion_backlight_toggle_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common =
        {
          .main_func = &prv_main,
          .uuid =
              {0xd4, 0xf7, 0xbe, 0x63, 0x97, 0xe6, 0x49, 0x52, 0xb2, 0x65, 0xdd, 0x4b, 0xce, 0x11,
               0xc1, 0x55},
          .visibility = ProcessVisibilityQuickLaunch,
        },
    /// The Quick Launch action that toggles the motion backlight.
    .name = pbl_i18n_noop("Toggle Motion Backlight"),
  };
  return &s_app_info.common;
}
