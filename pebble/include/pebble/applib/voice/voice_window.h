/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/util/uuid.h>

#include <pebble/applib/voice/dictation_session.h>
#include <pebble/services/voice_endpoint.h>

typedef struct VoiceUiData VoiceWindow;

//! Called with the outcome once the voice window is done, on the task that pushed it.
//! @param status Outcome of the session
//! @param text Transcription on success, owned by the voice window, or nullptr
//! @param timestamp Time parsed from the speech for NLP sessions, or 0
typedef void (*VoiceWindowResultHandler)(DictationSessionStatus status, char *text,
                                         uint32_t timestamp, void *context);

VoiceWindow *voice_window_create(char *buffer, size_t buffer_size,
                                 VoiceEndpointSessionType session_type);

void voice_window_destroy(VoiceWindow *voice_window);

// Push the voice window from App task or Main task
DictationSessionStatus voice_window_push(VoiceWindow *voice_window);

void voice_window_pop(VoiceWindow *voice_window);

void voice_window_set_confirmation_enabled(VoiceWindow *voice_window, bool enabled);

void voice_window_set_error_enabled(VoiceWindow *voice_window, bool enabled);

void voice_window_reset(VoiceWindow *voice_window);

//! Set the handler called with the outcome of each session.
void voice_window_set_result_handler(VoiceWindow *voice_window, VoiceWindowResultHandler handler,
                                     void *context);
