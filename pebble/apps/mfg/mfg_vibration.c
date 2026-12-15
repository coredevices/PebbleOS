/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_test_result.h"

#include <errno.h>

#include <pbl/drivers/haptics.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/applib/ui/vibes.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/mfg_info.h>
#include <pebble/ui/app_window_stack.h>

#define VIBE_COUNT               5
#define FAIL_DISPLAY_S           3
#define MAX_CALIBRATION_ATTEMPTS 3

typedef enum {
  STATE_CALIBRATE,
  STATE_WAITING,
  STATE_VIBING,
  STATE_ERROR,
} VibeTestState;

typedef struct {
  Window window;

  TextLayer title;
  TextLayer status;

  int wait;
  int vibe_count;
  int cali_attempts;
  VibeTestState state;
} AppData;

static void prv_handle_second_tick(struct pbl_tm *tick_time, TimeUnits units_changed) {
  AppData *data = app_state_get_user_data();

  const int WAIT_AFTER_CALIBRATION_S = 3;

  if (data->state == STATE_CALIBRATE) {
    uint8_t cali[PBL_HAPTICS_CALIBRATION_SIZE_MAX];
    size_t cali_len;
    int ret = pbl_haptics_calibrate(HAPTICS, cali, &cali_len);
    if (ret == 0) {
      mfg_info_set_haptics_cali(cali, cali_len);
      text_layer_set_text(&data->status, "CALIBRATED");
      data->state = STATE_WAITING;
    } else if (ret == -ENOTSUP) {
      text_layer_set_text(&data->status, "CALIBRATION SKIPPED");
      data->state = STATE_WAITING;
    } else if (++data->cali_attempts < MAX_CALIBRATION_ATTEMPTS) {
      text_layer_set_text(&data->status, "CALIBRATION RETRY");
      // Stay in STATE_CALIBRATE to retry on the next tick.
    } else {
      text_layer_set_text(&data->status, "CALIBRATION FAILED");
      mfg_test_result_report(MfgTestId_Vibration, false, 0);
      data->state = STATE_ERROR;
      data->wait = 0;
    }
  } else if (data->state == STATE_WAITING) {
    data->wait++;
    if (data->wait >= WAIT_AFTER_CALIBRATION_S) {
      text_layer_set_text(&data->status, "VIBING...");
      data->state = STATE_VIBING;
      data->vibe_count = 0;
    }
  } else if (data->state == STATE_VIBING) {
    vibes_long_pulse();
    data->vibe_count++;
    if (data->vibe_count >= VIBE_COUNT) {
      tick_timer_service_unsubscribe();
      mfg_test_result_confirm_push(MfgTestId_Vibration, "Vibration Result", "Vibration OK?");
    }
  } else if (data->state == STATE_ERROR) {
    data->wait++;
    if (data->wait >= FAIL_DISPLAY_S) {
      tick_timer_service_unsubscribe();
      app_window_stack_pop(false);
    }
  }
}

static void prv_handle_init(void) {
  AppData *data = app_malloc_check(sizeof(AppData));
  *data = (AppData){
    .wait = 0,
    .state = STATE_CALIBRATE,
  };

  app_state_set_user_data(data);

  Window *window = &data->window;
  window_init(window, "");
  window_set_fullscreen(window, true);

  TextLayer *title = &data->title;
  text_layer_init(title, &window->layer.bounds);
  text_layer_set_font(title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(title, GTextAlignmentCenter);
  text_layer_set_text(title, "VIBRATION TEST");
  layer_add_child(&window->layer, &title->layer);

  TextLayer *status = &data->status;
  text_layer_init(status,
                  &GRect(5, 70, window->layer.bounds.size.w - 5, window->layer.bounds.size.h - 70));
  text_layer_set_font(status, fonts_get_system_font(FONT_KEY_GOTHIC_24));
  text_layer_set_text_alignment(status, GTextAlignmentCenter);
  layer_add_child(&window->layer, &status->layer);

  app_window_stack_push(window, true /* Animated */);

  tick_timer_service_subscribe(SECOND_UNIT, prv_handle_second_tick);
}

static void s_main(void) {
  prv_handle_init();

  app_event_loop();

  tick_timer_service_unsubscribe();
  vibes_cancel();
}

const PebbleProcessMd *mfg_vibration_app_get_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &s_main,
    // UUID: f676085a-b130-4492-b6a1-85492602ba00
    .common.uuid =
        {0xf6, 0x76, 0x08, 0x5a, 0xb1, 0x30, 0x44, 0x92, 0xb6, 0xa1, 0x85, 0x49, 0x26, 0x02, 0xba,
         0x00},
    .name = "MfgVibration",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
