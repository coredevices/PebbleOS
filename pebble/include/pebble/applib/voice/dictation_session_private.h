/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/voice/dictation_session.h>
#include <pebble/applib/voice/voice_window.h>
#include <pebble/observers/observers.h>

struct DictationSession {
  VoiceWindow *voice_window;
  DictationSessionStatusCallback callback;
  void *context;
  bool in_progress;
  bool destroy_pending;
  bool awaiting_result; //!< In progress and in focus
  struct observer app_focus_observer;
};
