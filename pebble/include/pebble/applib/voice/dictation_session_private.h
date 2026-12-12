/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/event_service_client.h>
#include <pebble/applib/voice/dictation_session.h>
#include <pebble/applib/voice/voice_window.h>

struct DictationSession {
  VoiceWindow *voice_window;
  DictationSessionStatusCallback callback;
  void *context;
  bool in_progress;
  bool destroy_pending;
  EventServiceInfo dictation_result_sub;
  EventServiceInfo app_focus_sub;
};
