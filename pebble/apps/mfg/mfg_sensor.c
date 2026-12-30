/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_test_result.h"

#include <stdint.h>
#include <stdio.h>

#include <pbl/drivers/sensor.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/ui/app_window_stack.h>

#define STATUS_STRING_LEN 200

#define TEST_DURATION_MS   5000
#define RESULT_DISPLAY_MS  1000
#define SAMPLE_INTERVAL_MS 100

typedef enum {
  STATE_IDLE,
  STATE_TESTING,
  STATE_RESULT,
} TestState;

typedef struct {
  MfgTestId test_id;
  const char *name;
  const char *title;
  // Minimum variation required on each axis (in mG)
  int16_t min_variation_mg;
  int (*read_mg)(int16_t mg[3]);
  void (*set_enabled)(bool enabled);
} SensorTest;

static AppTimer *s_timer;

typedef struct {
  Window window;
  const SensorTest *test;

  TextLayer title;
  TextLayer status;
  char status_string[STATUS_STRING_LEN];

  TestState state;
  uint64_t state_start_time;

  // Track min/max per axis
  int16_t min_x, max_x;
  int16_t min_y, max_y;
  int16_t min_z, max_z;

  uint32_t sample_count;

  // Variation per axis
  int16_t variation_x;
  int16_t variation_y;
  int16_t variation_z;

  bool test_passed;
} AppData;

static void prv_update_display(void *context) {
  AppData *data = context;

  int16_t mg[3];
  int ret = data->test->read_mg(mg);

  if (ret != 0) {
    snprintf(data->status_string, sizeof(data->status_string), "%s ERROR:\n%d", data->test->name,
             ret);
    text_layer_set_text(&data->status, data->status_string);
    return;
  }

  const struct {
    int16_t x;
    int16_t y;
    int16_t z;
  } sample = {mg[0], mg[1], mg[2]};

  uint32_t elapsed = (uint32_t)(pbl_uptime_ticks() - data->state_start_time);

  switch (data->state) {
    case STATE_IDLE: {
      snprintf(data->status_string, sizeof(data->status_string),
               "X: %" PRIi16 " mG\nY: %" PRIi16 " mG\nZ: %" PRIi16 " mG\n\nPress SEL", sample.x,
               sample.y, sample.z);
      break;
    }

    case STATE_TESTING: {
      // Track min/max for each axis
      if (data->sample_count == 0) {
        data->min_x = data->max_x = sample.x;
        data->min_y = data->max_y = sample.y;
        data->min_z = data->max_z = sample.z;
      } else {
        if (sample.x < data->min_x)
          data->min_x = sample.x;
        if (sample.x > data->max_x)
          data->max_x = sample.x;
        if (sample.y < data->min_y)
          data->min_y = sample.y;
        if (sample.y > data->max_y)
          data->max_y = sample.y;
        if (sample.z < data->min_z)
          data->min_z = sample.z;
        if (sample.z > data->max_z)
          data->max_z = sample.z;
      }
      data->sample_count++;

      // Calculate current variations
      int16_t curr_var_x = data->max_x - data->min_x;
      int16_t curr_var_y = data->max_y - data->min_y;
      int16_t curr_var_z = data->max_z - data->min_z;

      snprintf(data->status_string, sizeof(data->status_string),
               "Testing...\nRotate device\n\nX: %" PRId16 " mG\nY: %" PRId16 " mG\nZ: %" PRId16
               " mG\n\n%" PRIu32 " sec remaining",
               curr_var_x, curr_var_y, curr_var_z, (TEST_DURATION_MS - elapsed) / 1000 + 1);

      if (elapsed >= TEST_DURATION_MS) {
        // Store final variations
        data->variation_x = curr_var_x;
        data->variation_y = curr_var_y;
        data->variation_z = curr_var_z;

        // Test passes if all axes vary by at least the minimum threshold
        data->test_passed = (data->variation_x >= data->test->min_variation_mg &&
                             data->variation_y >= data->test->min_variation_mg &&
                             data->variation_z >= data->test->min_variation_mg);

        mfg_test_result_report(data->test->test_id, data->test_passed, 0);

        data->state = STATE_RESULT;
        data->state_start_time = pbl_uptime_ticks();
      }
      break;
    }

    case STATE_RESULT: {
      if (elapsed >= RESULT_DISPLAY_MS) {
        app_window_stack_pop(false);
        return;
      }
      snprintf(data->status_string, sizeof(data->status_string),
               "%s: %s\n\nX: %" PRId16 " mG\nY: %" PRId16 " mG\nZ: %" PRId16 " mG",
               data->test->name, data->test_passed ? "PASS" : "FAIL", data->variation_x,
               data->variation_y, data->variation_z);
      break;
    }
  }

  text_layer_set_text(&data->status, data->status_string);
}

static void prv_select_click_handler(ClickRecognizerRef recognizer, void *context) {
  AppData *data = context;

  switch (data->state) {
    case STATE_IDLE:
      // Start test
      data->state = STATE_TESTING;
      data->state_start_time = pbl_uptime_ticks();
      data->sample_count = 0;
      break;

    default:
      break;
  }
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
}

static void prv_handle_init(const SensorTest *test) {
  AppData *data = app_malloc_check(sizeof(AppData));
  *data = (AppData){.test = test};

  if (test->set_enabled) {
    test->set_enabled(true);
  }

  app_state_set_user_data(data);

  Window *window = &data->window;
  window_init(window, "");
  window_set_fullscreen(window, true);

  TextLayer *title = &data->title;
  text_layer_init(title, &window->layer.bounds);
  text_layer_set_font(title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(title, GTextAlignmentCenter);
  text_layer_set_text(title, test->title);
  layer_add_child(&window->layer, &title->layer);

  TextLayer *status = &data->status;
  text_layer_init(status,
                  &GRect(5, 40, window->layer.bounds.size.w - 5, window->layer.bounds.size.h - 40));
  text_layer_set_font(status, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(status, GTextAlignmentCenter);
  layer_add_child(&window->layer, &status->layer);

  window_set_click_config_provider_with_context(window, prv_click_config_provider, data);

  data->state = STATE_IDLE;
  data->state_start_time = pbl_uptime_ticks();

  app_window_stack_push(window, true /* Animated */);

  s_timer = app_timer_register_repeatable(SAMPLE_INTERVAL_MS, prv_update_display, data, true);
}

static void prv_main(const SensorTest *test) {
  prv_handle_init(test);

  app_event_loop();

  app_timer_cancel(s_timer);
  if (test->set_enabled) {
    test->set_enabled(false);
  }
}

static int prv_accel_read_mg(int16_t mg[3]) {
  int32_t um_s2[3];
  int ret = pbl_sensor_read(ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000000U, um_s2, nullptr);
  if (ret != 0) {
    return ret;
  }

  // mg, 1 mg being 9806.65 um/s2
  for (int i = 0; i < 3; i++) {
    mg[i] = (int16_t)((int64_t)um_s2[i] * 20 / 196133);
  }

  PBL_LOG_DBG("Accel (mG): X:%" PRIi16 " Y:%" PRIi16 " Z:%" PRIi16, mg[0], mg[1], mg[2]);

  return 0;
}

static void prv_accel_main(void) {
  static const SensorTest s_test = {
    .test_id = MfgTestId_Accel,
    .name = "ACCEL",
    .title = "ACCEL TEST",
    .min_variation_mg = 500,
    .read_mg = prv_accel_read_mg,
  };

  prv_main(&s_test);
}

const PebbleProcessMd *mfg_accel_app_get_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &prv_accel_main,
    // UUID: ED2E214A-D4B5-4360-B5EC-612B9E49FB95
    .common.uuid =
        {0xED, 0x2E, 0x21, 0x4A, 0xD4, 0xB5, 0x43, 0x60, 0xB5, 0xEC, 0x61, 0x2B, 0x9E, 0x49, 0xFB,
         0x95},
    .name = "MfgAccel",
  };
  return (const PebbleProcessMd *)&s_app_info;
}

#ifdef CONFIG_SENSOR_MAG
static int prv_mag_read_mg(int16_t mg[3]) {
  int32_t nt[3];
  int ret = pbl_sensor_read(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN), 1000000000U, nt, nullptr);
  if (ret != 0) {
    return ret;
  }

  for (int i = 0; i < 3; i++) {
    mg[i] = (int16_t)(nt[i] / 100);
  }

  PBL_LOG_DBG("Mag (mG): X:%" PRIi16 " Y:%" PRIi16 " Z:%" PRIi16, mg[0], mg[1], mg[2]);

  return 0;
}

static void prv_mag_set_enabled(bool enabled) {
  (void)pbl_sensor_attr_set(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                            PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &(int32_t){enabled ? 20000 : 0});
}

static void prv_mag_main(void) {
  static const SensorTest s_test = {
    .test_id = MfgTestId_Mag,
    .name = "MAG",
    .title = "MAG TEST",
    .min_variation_mg = 100,
    .read_mg = prv_mag_read_mg,
    .set_enabled = prv_mag_set_enabled,
  };

  prv_main(&s_test);
}

const PebbleProcessMd *mfg_mag_app_get_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &prv_mag_main,
    // UUID: 3F4C8A2E-1B6D-4F9E-A3C5-7D8E9F0A1B2C
    .common.uuid =
        {0x3F, 0x4C, 0x8A, 0x2E, 0x1B, 0x6D, 0x4F, 0x9E, 0xA3, 0xC5, 0x7D, 0x8E, 0x9F, 0x0A, 0x1B,
         0x2C},
    .name = "MfgMag",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
#endif
