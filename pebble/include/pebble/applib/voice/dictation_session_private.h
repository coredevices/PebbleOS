/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/voice/dictation_session.h>
#include <pebble/applib/voice/voice_window.h>
#include <pebble/core/pebble_tasks.h>

struct DictationSession {
  VoiceWindow *voice_window;
  DictationSessionStatusCallback callback;
  void *context;
  bool in_progress;
  bool destroy_pending;
  bool delivering_result;
  bool awaiting_result; //!< Accept results even if an overlay covers a finished recording
  struct pbl_wire_subscriber app_focus_subscriber;
};
