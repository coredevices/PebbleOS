/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_audio.h"
#include "mfg_test_result.h"

#include <stdio.h>

#include <pbl/drivers/flash.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/system/firmware_storage.h>
#include <pebble/ui/app_window_stack.h>

// Samples read back from flash at once
#define PCM_BUFFER_SIZE 1024

#define RECORDING_MS      5000
#define SAMPLE_RATE_HZ    16000
#define SAMPLE_BITS       16
#define CAPTURE_MS        100
#define N_CHANNELS        2
#define N_SAMPLES         (N_CHANNELS * ((SAMPLE_RATE_HZ * RECORDING_MS) / 1000))
#define SAMPLE_SIZE_BYTES (SAMPLE_BITS / 8)
#define BLOCK_SIZE        (N_SAMPLES * SAMPLE_SIZE_BYTES)

#define FLASH_START PART_FIRMWARE_DEST_OFFSET
#define FLASH_END   (PART_FIRMWARE_DEST_OFFSET + PBL_ROUNDUP(BLOCK_SIZE, SUBSECTOR_SIZE_BYTES))

#define PROCESS_STATUS_STR_LEN 64

typedef struct {
  Window window;

  TextLayer title;
  TextLayer status;
  char status_text[PROCESS_STATUS_STR_LEN];
  uint32_t flash_addr;
  int16_t pcm[PCM_BUFFER_SIZE];
  bool in_testing;
  bool audio_playing;
  bool mic_recording;
  bool show_result_pending;
} AppData;

static size_t prv_audio_fill(int16_t *samples, size_t count) {
  AppData *app_data = app_state_get_user_data();
  static uint8_t s_mic = 0;
  const size_t bytes = count * N_CHANNELS * sizeof(int16_t);

  if (app_data->flash_addr - FLASH_START + bytes > BLOCK_SIZE) {
    app_data->flash_addr = FLASH_START;
    if (++s_mic >= N_CHANNELS) {
      mfg_audio_playback_stop();
      app_data->audio_playing = false;
      s_mic = 0;
      app_data->show_result_pending = true;
      return 0;
    }

    snprintf(app_data->status_text, PROCESS_STATUS_STR_LEN, "Playing MIC2");
  }

  int ret = pbl_flash_read(FLASH, app_data->flash_addr, (uint8_t *)app_data->pcm, bytes);
  if (ret < 0) {
    PBL_LOG_ERR("Flash read failed (%d)", ret);
    mfg_audio_playback_stop();
    app_data->audio_playing = false;
    s_mic = 0;
    app_data->show_result_pending = true;
    return 0;
  }
  app_data->flash_addr += bytes;
  for (size_t i = 0; i < count; i++) {
    samples[i] = app_data->pcm[N_CHANNELS * i + s_mic];
  }

  return count;
}

static void prv_start_playback(void) {
  AppData *app_data = app_state_get_user_data();

  app_data->audio_playing = mfg_audio_playback_start(0, prv_audio_fill) == 0;
}

static void prv_mic_data_handler(int16_t *samples, size_t sample_count) {
  AppData *app_data = app_state_get_user_data();

  if (app_data->flash_addr - FLASH_START > BLOCK_SIZE) {
    mfg_audio_capture_stop();
    app_data->mic_recording = false;
    app_data->flash_addr = FLASH_START;
    snprintf(app_data->status_text, PROCESS_STATUS_STR_LEN, "Playing MIC1");
    prv_start_playback();
    return;
  }
  int ret = pbl_flash_write(FLASH, app_data->flash_addr, (uint8_t *)samples,
                            sample_count * sizeof(int16_t));
  if (ret < 0) {
    PBL_LOG_ERR("Flash write failed (%d)", ret);
    mfg_audio_capture_stop();
    app_data->mic_recording = false;
    app_data->in_testing = false;
    window_set_overrides_back_button(&app_data->window, false);
    snprintf(app_data->status_text, PROCESS_STATUS_STR_LEN, "Flash write failed");
    return;
  }
  app_data->flash_addr += sample_count * sizeof(int16_t);
}

static void prv_recording_start(void) {
  AppData *app_data = app_state_get_user_data();
  app_data->flash_addr = FLASH_START;
  int ret = pbl_flash_erase(FLASH, FLASH_START, FLASH_END - FLASH_START);
  if (ret < 0) {
    PBL_LOG_ERR("Flash erase failed (%d)", ret);
    app_data->in_testing = false;
    snprintf(app_data->status_text, PROCESS_STATUS_STR_LEN, "Flash erase failed");
    return;
  }

  // Disable back button during recording/playback
  window_set_overrides_back_button(&app_data->window, true);

  snprintf(app_data->status_text, PROCESS_STATUS_STR_LEN, "Pls Speak");
  // Highest gain, to make it more audible in testing
  app_data->mic_recording =
      mfg_audio_capture_start(N_CHANNELS, INT32_MAX, prv_mic_data_handler) == 0;
}

static void prv_select_click_handler(ClickRecognizerRef recognizer, void *data) {
  AppData *app_data = app_state_get_user_data();
  if (!app_data->in_testing) {
    app_data->in_testing = true;
    prv_recording_start();
  }
}

static void prv_config_provider(void *data) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
}

static void prv_timer_callback(void *cb_data) {
  AppData *data = app_state_get_user_data();

  layer_mark_dirty(window_get_root_layer(&data->window));

  if (data->show_result_pending) {
    data->show_result_pending = false;
    mfg_test_result_confirm_push(MfgTestId_Mic, "Microphone Result", "Microphone OK?");
    return;
  }

  app_timer_register(500, prv_timer_callback, nullptr);
}

static void prv_handle_init(void) {
  AppData *data = app_malloc_check(sizeof(AppData));

  app_state_set_user_data(data);

  Window *window = &data->window;
  Layer *window_layer = window_get_root_layer(window);
  window_init(window, "");
  window_set_fullscreen(window, true);
  window_set_click_config_provider(window, prv_config_provider);

  TextLayer *title = &data->title;
  text_layer_init(title, &window->layer.bounds);
  text_layer_set_font(title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(title, GTextAlignmentCenter);
  text_layer_set_text(title, "MICROPHONE TEST");
  layer_add_child(&window->layer, &title->layer);

  TextLayer *status = &data->status;
  GRect bounds = window_layer->bounds;
  bounds.origin.y += 80;
  text_layer_init(status, &window->layer.bounds);
  text_layer_set_font(status, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(status, GTextAlignmentCenter);
  snprintf(data->status_text, PROCESS_STATUS_STR_LEN, "Press Sel to start");
  text_layer_set_text(status, data->status_text);
  layer_set_frame((Layer *)status, &bounds);
  layer_add_child(&window->layer, &status->layer);

  app_window_stack_push(window, true /* Animated */);
  app_timer_register(500, prv_timer_callback, nullptr);
}

static void prv_handler_deinit(void) {
  AppData *data = app_state_get_user_data();
  if (data->mic_recording) {
    mfg_audio_capture_stop();
  }
  if (data->audio_playing) {
    mfg_audio_playback_stop();
  }
}

static void s_main(void) {
  prv_handle_init();
  app_event_loop();
  prv_handler_deinit();
}

const PebbleProcessMd *mfg_mic_app_get_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &s_main,
    // UUID: 6b064482-dc20-45a9-804c-5002746b49f9
    .common.uuid =
        {0x6b, 0x06, 0x44, 0x82, 0xdc, 0x20, 0x45, 0xa9, 0x80, 0x4c, 0x50, 0x02, 0x74, 0x6b, 0x49,
         0xf9},
    .name = "MfgMic",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
