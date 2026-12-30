/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Included for its static window load handler
#include <apps/common/applib/voice/voice_window.c>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static VoiceUiData s_data;

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

// Nothing here starts a session or opens another window
PBL_WIRE_USER_CHANNEL_DEFINE(voice_chan);

void bt_conn_dialog_init(BtConnDialog *bt_dialog, char *text_buffer, size_t buffer_size) {
}

void bt_conn_dialog_push(BtConnDialog *bt_dialog, BtConnDialogResultHandler handler,
                         void *context) {
}

bool connection_service_peek_pebble_app_connection(void) {
  return 0;
}

void expandable_dialog_init(ExpandableDialog *expandable_dialog, const char *dialog_name) {
}

void expandable_dialog_set_header(ExpandableDialog *expandable_dialog, const char *header) {
}

void sys_get_time_ms(time_t *t, uint16_t *out_ms) {
}

void sys_light_enable_respect_settings(bool enable) {
}

void sys_light_reset_to_timed_mode(void) {
}

void sys_voice_cancel_dictation(VoiceSessionId session_id) {
}

uint32_t sys_voice_get_timestamp(void) {
  return 0;
}

size_t sys_voice_get_transcription(char *buffer, size_t buffer_size) {
  return 0;
}

VoiceSessionId sys_voice_start_dictation(VoiceEndpointSessionType session_type) {
  return 0;
}

void sys_voice_stop_dictation(VoiceSessionId session_id) {
}

void transcription_dialog_init(TranscriptionDialog *transcription_dialog) {
}

void transcription_dialog_keep_alive_on_select(TranscriptionDialog *transcription_dialog,
                                               bool keep_alive_on_select) {
}

void transcription_dialog_push(TranscriptionDialog *transcription_dialog,
                               WindowStack *window_stack) {
}

void transcription_dialog_set_callback(TranscriptionDialog *transcription_dialog,
                                       TranscriptionConfirmationCallback callback,
                                       void *callback_context) {
}

void transcription_dialog_update_text(TranscriptionDialog *transcription_dialog,
                                      char *transcription, uint16_t transcription_len) {
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(voice_window) {
  s_data = (VoiceUiData){};
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(voice_window) {
}

// Helpers
////////////////////////////////////

// Loads the window without starting a dictation session
static void prv_load(void) {
  Window *window = &s_data.mic_window.window;
  window_init(window, WINDOW_NAME("Voice"));
  window_set_user_data(window, &s_data);
  window_set_window_handlers(window, &(WindowHandlers){.load = prv_mic_window_load});
  window_set_on_screen(window, true, true);
}

static void prv_render(void) {
  window_render(&s_data.mic_window.window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(voice_window, listening) {
  prv_load();
  // The microphone as it rests once unfolded
  kino_layer_set_reel_with_resource(&s_data.mic_window.icon_layer,
                                    RESOURCE_ID_VOICE_MICROPHONE_LARGE);
  layer_set_hidden(&s_data.mic_window.icon_layer.layer, false);
  prv_show_mic_text(&s_data, "Listening");
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(voice_window, listening_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_load();
  // The microphone as it rests once unfolded
  kino_layer_set_reel_with_resource(&s_data.mic_window.icon_layer,
                                    RESOURCE_ID_VOICE_MICROPHONE_LARGE);
  layer_set_hidden(&s_data.mic_window.icon_layer.layer, false);
  prv_show_mic_text(&s_data, "Listening");
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(voice_window, waiting) {
  prv_load();
  s_data.mic_window.mic_dot_radius = MIC_DOT_MAX_RADIUS;
  layer_set_hidden(&s_data.mic_window.mic_dot_layer, false);
  ProgressLayer *progress = &s_data.mic_window.progress_bar.progress_layer;
  progress_layer_set_progress(progress, 50);
  layer_set_hidden(&progress->layer, false);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(voice_window, waiting_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_load();
  s_data.mic_window.mic_dot_radius = MIC_DOT_MAX_RADIUS;
  layer_set_hidden(&s_data.mic_window.mic_dot_layer, false);
  ProgressLayer *progress = &s_data.mic_window.progress_bar.progress_layer;
  progress_layer_set_progress(progress, 50);
  layer_set_hidden(&progress->layer, false);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
