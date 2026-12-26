/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/voice/dictation_session.h>
#include <pebble/applib/voice/dictation_session_private.h>
#include <pebble/applib/voice/voice_window.h>
#include <pebble/applib/voice/voice_window_private.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/syscalls.h>

APPLIB_TYPE_SIZE(DictationSession, 0, 1284);

#ifdef CONFIG_MIC

static void prv_stop_session(DictationSession *session) {
  session->in_progress = false;
  session->awaiting_result = false;
  if (pebble_task_get_current() == PebbleTask_App) {
    pbl_wire_unsubscribe(&session->app_focus_subscriber);
  }
}

static void prv_handle_transcription_result(DictationSessionStatus status, char *text,
                                            uint32_t timestamp, void *context) {
  PBL_ASSERTN(context);
  DictationSession *session = context;
  if (!session->awaiting_result) {
    return;
  }

  PBL_LOG_DBG("Exiting with status code: %" PRId8, status);
  session->awaiting_result = false;
  session->delivering_result = true;
  session->callback(session, status, text, session->context);
  session->delivering_result = false;
  voice_window_reset(session->voice_window);
  prv_stop_session(session);

  if (session->destroy_pending) {
    dictation_session_destroy(session);
  }
}

static void prv_app_focus_handler(void *data, void *context) {
  DictationSession *session = context;
  if (!session->in_progress || session->delivering_result) {
    return;
  }
  VoiceWindow *window = session->voice_window;
  if ((bool)(uintptr_t)data) {
    session->awaiting_result = true;
    voice_window_regain_focus(window);
    return;
  }

  session->awaiting_result = voice_window_lose_focus(window);
}

#endif

DictationSession *dictation_session_create(uint32_t buffer_size,
                                           DictationSessionStatusCallback callback, void *context) {
#ifdef CONFIG_MIC
  if (!callback) {
    return nullptr;
  }

  // Old versions of the Android app (<3.5) will allow voice replies (which also use this code-path)
  // but don't set the capability flag, so we don't want to block all requests here, just those from
  // apps. This will result in apps not being able to use the voice APIs unless the phone has the
  // capability flag set, which is what we want.
  bool from_app = (pebble_task_get_current() == PebbleTask_App) &&
                  !app_install_id_from_system(sys_process_manager_get_current_process_id());
  if (from_app && !sys_system_pp_has_capability(PBL_PP_CAP_VOICE_API)) {
    PBL_LOG_WRN(
        "No phone connected or phone app does not support app-initiated dictation sessions");
    return nullptr;
  }

  DictationSession *session = applib_type_malloc(DictationSession);
  if (!session) {
    return nullptr;
  }

  char *buffer = nullptr;
  if (buffer_size > 0) {
    buffer = applib_malloc(buffer_size);
    if (!buffer) {
      applib_free(session);
      return nullptr;
    }
  }

  VoiceWindow *voice_window =
      voice_window_create(buffer, buffer_size, VoiceEndpointSessionTypeDictation);
  if (!voice_window) {
    applib_free(buffer);
    applib_free(session);
    return nullptr;
  }

  *session = (DictationSession){
    .callback = callback,
    .context = context,
    .voice_window = voice_window,
  };
  voice_window_set_result_handler(voice_window, prv_handle_transcription_result, session);

  if (pebble_task_get_current() == PebbleTask_App) {
    session->app_focus_subscriber = (struct pbl_wire_subscriber){
      .chan = &app_did_focus_chan,
      .fn = prv_app_focus_handler,
      .context = session,
    };
  }
#else
  DictationSession *session = nullptr;
#endif

  return session;
}

void dictation_session_destroy(DictationSession *session) {
#ifdef CONFIG_MIC
  if (!session) {
    return;
  }

  if (session->in_progress) {
    // we can't destroy a session while it is in progress,
    // so we mark it as destroy pending and we'll destroy it later
    session->destroy_pending = true;
    return;
  }

  voice_window_destroy(session->voice_window);
  applib_free(session);
#endif
}

void dictation_session_enable_confirmation(DictationSession *session, bool is_enabled) {
#ifdef CONFIG_MIC
  if (!session || session->in_progress) {
    return;
  }
  voice_window_set_confirmation_enabled(session->voice_window, is_enabled);
#endif
}

void dictation_session_enable_error_dialogs(DictationSession *session, bool is_enabled) {
#ifdef CONFIG_MIC
  if (!session || session->in_progress) {
    return;
  }
  voice_window_set_error_enabled(session->voice_window, is_enabled);
#endif
}

DictationSessionStatus dictation_session_start(DictationSession *session) {
#ifdef CONFIG_MIC
  if (!session || session->in_progress) {
    return DictationSessionStatusFailureInternalError;
  }

  DictationSessionStatus result = voice_window_push(session->voice_window);
  if (result != DictationSessionStatusSuccess) {
    return result;
  }

  session->in_progress = true;
  session->awaiting_result = true;
  if (pebble_task_get_current() == PebbleTask_App) {
    pbl_wire_subscribe(&session->app_focus_subscriber);
  }
  return result;
#else
  return DictationSessionStatusFailureInternalError;
#endif
}

DictationSessionStatus dictation_session_stop(DictationSession *session) {
#ifdef CONFIG_MIC
  if (!session || !session->in_progress) {
    return DictationSessionStatusFailureInternalError;
  }
  // Delivery already closed the window and owns cleanup until the callback returns.
  if (!session->delivering_result) {
    prv_stop_session(session);
    voice_window_pop(session->voice_window);
    if (session->destroy_pending) {
      dictation_session_destroy(session);
    }
  }
  return DictationSessionStatusSuccess;
#else
  return DictationSessionStatusFailureInternalError;
#endif
}
