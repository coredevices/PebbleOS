/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_test_result.h"

#include <pbl/drivers/backlight.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/ui/app_window_stack.h>
#include <pebble/applib/ui/window.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/light.h>

typedef enum {
  TestPattern_White,
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  TestPattern_Red,
  TestPattern_Green,
  TestPattern_Blue,
  TestPattern_Black,
#endif
  NumTestPatterns
} TestPattern;

typedef struct {
  Window window;
  TestPattern test_pattern;
} AppData;

static void prv_update_proc(struct Layer *layer, GContext *ctx) {
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, &layer->bounds);

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  AppData *app_data = app_state_get_user_data();

  PBL_LOG_INFO("backlight id:%d", app_data->test_pattern);
  switch (app_data->test_pattern) {
    case TestPattern_White:
      (void)pbl_backlight_set_color(BACKLIGHT, BACKLIGHT_COLOR_WHITE);
      break;
    case TestPattern_Red:
      (void)pbl_backlight_set_color(BACKLIGHT, BACKLIGHT_COLOR_RED);
      break;
    case TestPattern_Green:
      (void)pbl_backlight_set_color(BACKLIGHT, BACKLIGHT_COLOR_GREEN);
      break;
    case TestPattern_Blue:
      (void)pbl_backlight_set_color(BACKLIGHT, BACKLIGHT_COLOR_BLUE);
      break;
    case TestPattern_Black:
      (void)pbl_backlight_set_color(BACKLIGHT, BACKLIGHT_COLOR_BLACK);
      break;
    default:
      break;
  }
#endif
}

static void prv_button_click_handler(ClickRecognizerRef recognizer, void *data) {
  AppData *app_data = app_state_get_user_data();

  app_data->test_pattern++;

  if (app_data->test_pattern >= NumTestPatterns) {
    mfg_test_result_confirm_push(MfgTestId_Backlight, "Backlight Result", "Backlight OK?");
    return;
  }

  layer_mark_dirty(&app_data->window.layer);
}

static void prv_config_provider(void *data) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_button_click_handler);
}

static void prv_handle_init(void) {
  AppData *data = app_malloc_check(sizeof(AppData));
  *data = (AppData){.test_pattern = (TestPattern)(uintptr_t)app_manager_get_task_context()->args};

  app_state_set_user_data(data);

  Window *window = &data->window;
  window_init(window, "");
  window_set_fullscreen(window, true);
  window_set_click_config_provider(window, prv_config_provider);

  Layer *layer = window_get_root_layer(window);
  layer_set_update_proc(layer, prv_update_proc);

  app_window_stack_push(window, true /* Animated */);
}

static void s_main(void) {
  light_enable(true);

  prv_handle_init();

  app_event_loop();

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  (void)pbl_backlight_set_color(BACKLIGHT, BACKLIGHT_COLOR_WARM_WHITE);
#endif

  light_enable(false);
}

const PebbleProcessMd *mfg_backlight_app_get_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &s_main,
    // UUID: 2d825a20-2fa3-4b26-be6f-ab41d1280c73
    .common.uuid =
        {0x2d, 0x82, 0x5a, 0x20, 0x2f, 0xa3, 0x4b, 0x26, 0xbe, 0x6f, 0xab, 0x41, 0xd1, 0x28, 0x0c,
         0x73},
    .name = "MfgBacklight",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
