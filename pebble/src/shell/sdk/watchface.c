/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/fatal.h>
#include <pbl/logging/logging.h>

#include <pebble/apps/system/launcher/launcher.h>
#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/apps/system_app_ids.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/dialogs/expandable_dialog.h>
#include <pebble/popups/timeline/peek.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/compositor/compositor_transitions.h>
#include <pebble/shell/sdk/shell_sdk.h>
#include <pebble/shell/sdk/watchface.h>
#include <pebble/shell/system_app_state_machine.h>
#include <pebble/ui/modals/modal_manager.h>

typedef struct WatchfaceData {
  ClickManager click_manager;
  ButtonId button_pressed;
  AppInstallId active_watchface;
} WatchfaceData;

static WatchfaceData s_watchface_data;

void watchface_launch_default(const CompositorTransition *animation) {
  app_manager_put_launch_app_event(&(AppLaunchEventConfig){
    .id = watchface_get_default_install_id(),
    .common.transition = animation,
  });
}

static void prv_launch_app_via_button(AppLaunchEventConfig *config, ClickRecognizerRef recognizer) {
  config->common.button = click_recognizer_get_button_id(recognizer);
  app_manager_put_launch_app_event(config);
}

static void prv_launch_launcher(ClickRecognizerRef recognizer, void *data) {
  static const LauncherMenuArgs s_launcher_args = {.reset_scroll = true};
  prv_launch_app_via_button(
      &(AppLaunchEventConfig){
        .id = APP_ID_LAUNCHER_MENU,
        .common.args = &s_launcher_args,
      },
      recognizer);
}

static void prv_launch_timeline(ClickRecognizerRef recognizer, void *data) {
  static TimelineArgs s_timeline_args = {
    .pin_id = UUID_INVALID_INIT,
  };
  switch (click_recognizer_get_button_id(recognizer)) {
    case BUTTON_ID_DOWN:
      s_timeline_args.direction = TimelineIterDirectionFuture;
      break;
    case BUTTON_ID_UP:
      s_timeline_args.direction = TimelineIterDirectionPast;
      break;
    default:
      pbl_panic();
  }

  prv_launch_app_via_button(
      &(AppLaunchEventConfig){
        .id = APP_ID_TIMELINE,
        .common.args = &s_timeline_args,
      },
      recognizer);
}

static void prv_configure_click(ButtonId button_id, ClickHandler click_handler) {
  WatchfaceData *data = &s_watchface_data;
  ClickConfig *cfg = &data->click_manager.recognizers[button_id].config;
  cfg->click.handler = click_handler;
}

static void prv_watchface_configure_click_handlers(void) {
  prv_configure_click(BUTTON_ID_SELECT, prv_launch_launcher);
  prv_configure_click(BUTTON_ID_DOWN, prv_launch_timeline);
  prv_configure_click(BUTTON_ID_UP, prv_launch_timeline);
}

void watchface_init(void) {
  WatchfaceData *data = &s_watchface_data;
  click_manager_init(&data->click_manager);
  prv_watchface_configure_click_handlers();
}

void watchface_handle_button_event(PebbleEvent *e) {
  // Only handle button press if app state indicates that the app is still running
  // which is not in the process of closing
  WatchfaceData *data = &s_watchface_data;
  if (app_manager_get_task_context()->closing_state == ProcessRunState_Running) {
    data->button_pressed = e->button.button_id;
    switch (e->type) {
      case PEBBLE_BUTTON_DOWN_EVENT:
        click_recognizer_handle_button_down(&data->click_manager.recognizers[e->button.button_id]);
        break;
      case PEBBLE_BUTTON_UP_EVENT:
        click_recognizer_handle_button_up(&data->click_manager.recognizers[e->button.button_id]);
        break;
      default:
        pbl_panic("Invalid event type: %u", e->type);
        break;
    }
  }
}

void watchface_reset_click_manager(void) {
  WatchfaceData *data = &s_watchface_data;
  click_manager_reset(&data->click_manager);
}
