/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <time.h>

#include <pbl/wire/wire.h>

#include <pebble/applib/app_timer.h>
#include <pebble/applib/voice/dictation_session.h>
#include <pebble/applib/voice/loading_layer.h>
#include <pebble/applib/voice/transcription_dialog.h>
#include <pebble/applib/voice/voice_window.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/property_animation.h>
#include <pebble/graphics/ui/action_bar_layer.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/services/voice/voice.h>
#include <pebble/ui/dialogs/bt_conn_dialog.h>
#include <pebble/ui/dialogs/expandable_dialog.h>
#include <pebble/ui/dialogs/simple_dialog.h>
#include <pebble/ui/kino/layer.h>

typedef enum {
  StateStart,               // Start state. Nothing happens
  StateStartWaitForReady,   // Dot flies in
  StateWaitForReady,        // Progress bar shows and animates, dot pulses
  StateRecording,           // Microphone unfolds and text appears
  StateStopRecording,       // Microphone folds up again and text disappears
  StateWaitForResponse,     // Dot pulses, progress bar shown
  StateStopWaitForResponse, // Progress bar shrinks
  StateTransitionToText,    // Dot flies out, text window pushed
  StateError,
  StateFinished,
  StateExiting,
} VoiceUiState;

typedef struct VoiceUiData {
  struct {
    Window window;
    KinoLayer icon_layer;
    Animation *mic_dot_anim;
    Layer mic_dot_layer;
    int16_t mic_dot_radius;
    TextLayer text_layer;
    char text_buffer[48]; // Fits "Retrying offline" with room for i18n
    StatusBarLayer status_bar;
    LoadingLayer progress_bar;
    PropertyAnimation *progress_anim;
    PropertyAnimation *fly_anim;
    ActionBarLayer action_bar; // On the window while recording
    GBitmap lock_icon;
    GBitmap check_icon;
  } mic_window;

  union {
    TranscriptionDialog transcription_dialog;
    ExpandableDialog long_error_dialog;
    SimpleDialog short_error_dialog;
    BtConnDialog bt_dialog;
    Dialog dialog;
  };

  VoiceUiState state;
  bool speech_detected;
  bool locked; //!< Recording goes on through silence
  bool transcription_dialog_keep_alive_on_select;
  char *message;
  size_t message_len;
  uint32_t timestamp; // 32 bits, like the dictation event; keeps the 3.x heap size
  uint8_t error_count;
  bool last_session_successful;
  uint8_t num_sessions;
  AppTimer *dictation_timeout;
  struct pbl_wire_subscriber voice_subscriber;
  VoiceWindowResultHandler result_handler;
  void *result_context;
  AppTimer *result_timer; //!< Delivers the result once the exit is done
  DictationSessionStatus result_status;
  DictationSessionStatus error_exit_status;

  char error_text_buffer[150];

  // For API access
  size_t buffer_size;
  bool show_confirmation_dialog;
  bool show_error_dialog;

  // Used to keep track of total elapsed time of transcriptions
  uint64_t start_ms;
  uint64_t elapsed_ms;

  VoiceSessionId session_id;
  VoiceEndpointSessionType session_type;
} VoiceUiData;

void voice_window_lose_focus(VoiceWindow *voice_window);

void voice_window_regain_focus(VoiceWindow *voice_window);

void voice_window_transcription_dialog_keep_alive_on_select(VoiceWindow *voice_window,
                                                            bool keep_alive_on_select);
