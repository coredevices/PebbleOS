/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "speech_end.h"

#include <string.h>

#include <pbl/bluetooth/responsiveness.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/session.h>

#include <pebble/services/audio_endpoint.h>
#include <pebble/services/mic_manager.h>
#ifdef CONFIG_SERVICE_MIC_STREAM
#include <pebble/services/mic_stream.h>
#endif
#include <pbl/kernel/malloc.h>
#include <pbl/util/uuid.h>

#include <pebble/process_management/app_manager.h>
#include <pebble/services/voice/transcription.h>
#include <pebble/services/voice/voice.h>
#include <pebble/services/voice/voice_speex.h>
#include <pebble/services/voice_endpoint.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DEFINE(service_voice, CONFIG_SERVICE_VOICE_LOG_LEVEL);

#define TIMEOUT_SESSION_SETUP  (8000)
#define TIMEOUT_SESSION_RESULT (15000)

// Buffer size
#define MAX_ENCODED_FRAME_SIZE (200)

typedef enum {
  SessionState_Idle = 0,
  SessionState_StartSession,
  SessionState_VoiceEndpointSetupReceived,
  SessionState_AudioEndpointSetupReceived,
  SessionState_Recording,
  SessionState_Finishing, //!< Stopped, sending what was recorded until then
  SessionState_WaitForSessionResult,
} SessionState;

static SessionState s_state = SessionState_Idle;

static PBL_MUTEX_DEFINE(s_lock);

// Handle requests from apps
static bool s_from_app;
static VoiceEndpointSessionType s_session_type;
static Uuid s_app_uuid;

static AudioEndpointSessionId s_session_id = AUDIO_ENDPOINT_SESSION_INVALID_ID;

static void prv_session_setup_timeout(struct pbl_work *work);
static void prv_session_result_timeout(struct pbl_work *work);
static void prv_finish_recording(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_setup_timeout, prv_session_setup_timeout);
static PBL_DELAYED_WORK_DEFINE(s_result_timeout, prv_session_result_timeout);
static PBL_WORK_DEFINE(s_finish_work, prv_finish_recording);

// Session generation & teardown guards to mitigate race conditions between explicit cancel
// and timeout callbacks executing on the timer thread.
static uint32_t s_session_generation = 0;   // Monotonic session counter
static uint32_t s_timeout_generation = 0;   // Generation tied to currently scheduled timeout
static bool s_teardown_in_progress = false; // Debounce concurrent teardown paths

PBL_WIRE_USER_CHANNEL_DEFINE(voice_chan);

//! Result of the last session, kept for the task that started it until the next session starts
typedef struct {
  uint32_t timestamp;
  char sentence[];
} VoiceResult;

static VoiceResult *s_result;
static PebbleTask s_result_task = PebbleTask_Unknown;

//! Expects s_lock is held by caller
static void prv_free_result(void) {
  pbl_free(s_result);
  s_result = nullptr;
}

static void prv_send_event(VoiceEventType event_type, VoiceStatus status);

static SpeechEnd s_speech_end;

static void prv_encode_and_send(int16_t *samples) {
  uint8_t encoded_buffer[MAX_ENCODED_FRAME_SIZE];
  int encoded_bytes = voice_speex_encode_frame(samples, encoded_buffer, sizeof(encoded_buffer));

  if (encoded_bytes > 0) {
    audio_endpoint_add_frame(s_session_id, encoded_buffer, encoded_bytes);
  } else {
    PBL_LOG_DBG("Failed to encode audio frame");
  }
}

static void prv_audio_data_handler(int16_t *samples, size_t sample_count, void *context) {
  if (!voice_speex_is_initialized()) {
    PBL_LOG_DBG("Speex not initialized, dropping audio data");
    return;
  }

  if ((s_state != SessionState_Recording) && (s_state != SessionState_Finishing)) {
    PBL_LOG_DBG("Not recording, dropping audio data");
    return;
  }

  // Additional safety check - ensure we have a valid session
  if (s_session_id == AUDIO_ENDPOINT_SESSION_INVALID_ID) {
    return;
  }

  // Ensure we have the right amount of data for a frame
  size_t expected_samples = voice_speex_get_frame_size();
  if (sample_count != expected_samples) {
    PBL_LOG_DBG("Unexpected audio sample count: got %zu, expected %zu", sample_count,
                expected_samples);
    return;
  }

  // Before the encoder, which applies its gain in place
  if (s_state == SessionState_Recording) {
    switch (speech_end_process(&s_speech_end, samples, sample_count)) {
      case SpeechEndResultSpeech:
        prv_send_event(VoiceEventTypeSpeechDetected, VoiceStatusSuccess);
        break;
      case SpeechEndResultEnd:
        // The voice UI stops the session, as it does when the user presses select
        prv_send_event(VoiceEventTypeSilenceDetected, VoiceStatusSuccess);
        break;
      case SpeechEndResultNone:
        break;
    }
  }

  prv_encode_and_send(samples);
}

// The encoder is only kept for a session, not to hold its buffers forever after the first one
static bool s_has_encoder;

static void prv_release_encoder(void) {
  speech_end_deinit(&s_speech_end);
  if (s_has_encoder) {
    voice_speex_deinit();
    s_has_encoder = false;
  }
}

static void prv_teardown_session(void) {
  // Reset communication session responsiveness to default after voice session ends
  voice_endpoint_set_fast_link(false);
}

//! Stops at once, dropping the audio not sent yet
static void prv_stop_recording(void) {
  PBL_LOG_DBG("prv_stop_recording called - stopping mic and audio endpoint transfer");

  // First, set state to non-recording to prevent any new audio processing
  s_state = SessionState_WaitForSessionResult;

  // Stop audio endpoint transfer BEFORE stopping microphone
  // This prevents new frames from being added while the endpoint shuts down
  audio_endpoint_stop_transfer(s_session_id);

  mic_manager_release(MicClientVoiceDictation);

  prv_teardown_session();

  // The microphone is stopped, so it no longer touches the encoder
  prv_release_encoder();
}

static void prv_cancel_recording(void) {
  PBL_LOG_DBG("prv_cancel_recording called - cancelling mic and audio endpoint transfer");
  mic_manager_release(MicClientVoiceDictation);
  prv_release_encoder();

  audio_endpoint_cancel_transfer(s_session_id);
  prv_teardown_session();
}

static void prv_cancel_early_session(void) {
  // For early cancellation, only cancel the audio endpoint transfer
  // The microphone was never started
  audio_endpoint_cancel_transfer(s_session_id);
  prv_teardown_session();
}

static void prv_reset(void) {
  prv_release_encoder();
  s_state = SessionState_Idle;
  s_session_id = AUDIO_ENDPOINT_SESSION_INVALID_ID;
  mic_manager_set_dictation_active(false);
}

static void prv_cancel_session(void) {
  prv_cancel_recording();
  prv_reset();
}

static void prv_stop_timeouts(void) {
  pbl_delayed_work_cancel(&s_setup_timeout);
  pbl_delayed_work_cancel(&s_result_timeout);
}

static void prv_start_result_timeout(void) {
  pbl_delayed_work_cancel(&s_setup_timeout);
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_result_timeout,
                              PBL_MSEC(TIMEOUT_SESSION_RESULT));
}

//! Sends the end of the recording: the audio still queued, then what the encoder holds back. Runs
//! on SysWorkq as the encoder needs its stack, a batch at a time so that Bluetooth keeps up.
static void prv_finish_recording(struct pbl_work *work) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_state != SessionState_Finishing) {
    // Ended meanwhile
    pbl_mutex_unlock(&s_lock);
    return;
  }

  if (mic_manager_drain(MicClientVoiceDictation)) {
    pbl_mutex_unlock(&s_lock);
    (void)pbl_work_submit(&pbl_sys_workq, &s_finish_work);
    return;
  }

  // The encoder looks ahead: the end of the last frame only comes out with the next one
  int16_t *silence = voice_speex_get_frame_buffer();
  memset(silence, 0, voice_speex_get_frame_size() * sizeof(int16_t));
  prv_encode_and_send(silence);

  prv_stop_recording();
  prv_start_result_timeout();
  pbl_mutex_unlock(&s_lock);
}

static void prv_audio_transfer_stopped_handler(AudioEndpointSessionId session_id) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  PBL_LOG_DBG("prv_audio_transfer_stopped_handler called with session_id=%d (current=%d)",
              session_id, s_session_id);

  if (s_session_id != session_id) {
    PBL_LOG_WRN(
        "Received audio transfer message when no session was in progress ("
        "%d)",
        session_id);
    pbl_mutex_unlock(&s_lock);
    return;
  }

  if (s_state != SessionState_Recording) {
    PBL_LOG_WRN(
        "Received stop message from phone after audio session "
        "stopped/cancelled");
    pbl_mutex_unlock(&s_lock);
    return;
  }

  PBL_LOG_DBG("Stopping recording due to phone request");
  // TODO: Handle this better: there is no feedback to the UI that we've stopped recording
  s_state = SessionState_WaitForSessionResult;
  prv_stop_recording();
  s_timeout_generation = s_session_generation;
  prv_start_result_timeout();
  pbl_mutex_unlock(&s_lock);
}

static bool prv_start_recording(void) {
  PBL_LOG_DBG("prv_start_recording called");
  // Start microphone with Speex frame buffer
  int16_t *frame_buffer = voice_speex_get_frame_buffer();
  size_t frame_size_samples = voice_speex_get_frame_size(); // Get frame size in samples

  PBL_LOG_DBG("Got Speex frame buffer: %p, frame_size_samples: %zu", frame_buffer,
              frame_size_samples);

  if (frame_buffer && frame_size_samples > 0) {
    PBL_LOG_DBG("Starting microphone with frame buffer");
    if (!speech_end_init(&s_speech_end)) {
      PBL_LOG_WRN("No end-of-speech detection: out of memory");
    }
    if (!mic_manager_acquire(MicClientVoiceDictation, &prv_audio_data_handler, nullptr,
                             frame_buffer, frame_size_samples, nullptr, nullptr)) {
      PBL_LOG_ERR("Failed to start microphone for voice session");
      return false;
    }
    PBL_LOG_DBG("Microphone started successfully");
  } else {
    PBL_LOG_ERR("Invalid Speex frame buffer");
    return false;
  }

  return true;
}

static void prv_send_event(VoiceEventType event_type, VoiceStatus status) {
  pbl_wire_publish(&voice_chan, voice_event_datum(event_type, status, 0));
}

//! Expects s_lock is held by caller
static void prv_handle_subsystem_started(SessionState transition_to_state) {
  PBL_LOG_DBG("prv_handle_subsystem_started called: transition_to_state=%d, current_state=%d",
              transition_to_state, s_state);

  PBL_ASSERTN(transition_to_state == SessionState_VoiceEndpointSetupReceived ||
              transition_to_state == SessionState_AudioEndpointSetupReceived);

  if (s_state == SessionState_Idle) { // we error'ed out
    PBL_LOG_DBG("Session already errored out (state=Idle), ignoring subsystem start");
    return;
  }

  if (s_state == SessionState_StartSession) {
    // we are still waiting for one of the subsystems to be ready
    PBL_LOG_DBG("First subsystem ready, transitioning to state %d", transition_to_state);
    s_state = transition_to_state;
  } else {
    PBL_ASSERTN((s_state == SessionState_VoiceEndpointSetupReceived ||
                 s_state == SessionState_AudioEndpointSetupReceived) &&
                (transition_to_state != s_state));

    PBL_LOG_DBG("Both subsystems ready, transitioning to Recording state");
    s_state = SessionState_Recording;

    prv_stop_timeouts();

    PBL_LOG_DBG("Starting recording now that both subsystems are ready");
    if (!prv_start_recording()) {
      PBL_LOG_ERR("Voice session setup failed while starting recording");
      prv_cancel_session();
      prv_send_event(VoiceEventTypeSessionSetup, VoiceStatusErrorGeneric);
      return;
    }

    // Indicate to the UI that we have started recording
    prv_send_event(VoiceEventTypeSessionSetup, VoiceStatusSuccess);
  }
}

static void prv_session_result_timeout(struct pbl_work *work) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_teardown_in_progress || (s_timeout_generation != s_session_generation)) {
    PBL_LOG_DBG("Ignoring stale session result timeout (t_gen=%" PRIu32 " cur=%" PRIu32
                " teardown=%d)",
                s_timeout_generation, s_session_generation, s_teardown_in_progress);
    pbl_mutex_unlock(&s_lock);
    return;
  }

  PBL_ASSERTN(s_state == SessionState_WaitForSessionResult);

  prv_reset();
  PBL_LOG_WRN("Timeout waiting for session result");

  prv_send_event(VoiceEventTypeSessionResult, VoiceStatusTimeout);

  pbl_mutex_unlock(&s_lock);
}

static void prv_session_setup_timeout(struct pbl_work *work) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_teardown_in_progress || (s_timeout_generation != s_session_generation)) {
    PBL_LOG_DBG("Ignoring stale session setup timeout (t_gen=%" PRIu32 " cur=%" PRIu32
                " teardown=%d)",
                s_timeout_generation, s_session_generation, s_teardown_in_progress);
    pbl_mutex_unlock(&s_lock);
    return;
  }

  PBL_ASSERTN(s_state == SessionState_StartSession ||
              s_state == SessionState_VoiceEndpointSetupReceived ||
              s_state == SessionState_AudioEndpointSetupReceived);

  prv_cancel_session();
  PBL_LOG_WRN("Timeout waiting for session setup result ");

  prv_send_event(VoiceEventTypeSessionSetup, VoiceStatusTimeout);

  pbl_mutex_unlock(&s_lock);
}

static VoiceStatus prv_get_status_from_result(VoiceEndpointResult result) {
  VoiceStatus status;
  switch (result) {
    case VoiceEndpointResultFailServiceUnavailable:
      status = VoiceStatusErrorConnectivity;
      break;
    case VoiceEndpointResultFailDisabled:
      status = VoiceStatusErrorDisabled;
      break;
    case VoiceEndpointResultFailInvalidRecognizerResponse:
      status = VoiceStatusRecognizerResponseError;
      break;
    case VoiceEndpointResultFailTimeout:
    case VoiceEndpointResultFailRecognizerError:
    case VoiceEndpointResultFailInvalidMessage:
    default:
      status = VoiceStatusErrorGeneric;
      break;
  }
  return status;
}

void voice_init(void) {
  // Speex encoder is now initialized lazily when a dictation session starts
}

// This will kick off a dictation session. After the setup session message is sent via the
// voice control endpoint, we wait for a session ready response via the
// voice_handle_session_setup_result call or a session setup timeout occurs (timer callback
// prv_session_setup_timeout)
VoiceSessionId voice_start_dictation(VoiceEndpointSessionType session_type) {
  PBL_LOG_DBG("voice_start_dictation called with session_type: %d", session_type);
  if ((session_type >= VoiceEndpointSessionTypeCount) ||
      (session_type == VoiceEndpointSessionTypeAudioStream)) {
    // App audio streams go through mic_stream, which gates them
    return VOICE_SESSION_ID_INVALID;
  }
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_state != SessionState_Idle) {
    PBL_LOG_DBG("Voice service not idle (state: %d), returning invalid session", s_state);
    pbl_mutex_unlock(&s_lock);
    return VOICE_SESSION_ID_INVALID;
  }
  // Keeps apps off the mic and the audio endpoint until prv_reset()
  mic_manager_set_dictation_active(true);
  pbl_mutex_unlock(&s_lock);

#ifdef CONFIG_SERVICE_MIC_STREAM
  // Dictation takes the mic, the encoder and the phone-side audio session away from an app
  mic_stream_service_handle_system_preempt();
#endif
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_state != SessionState_Idle) {
    // Another start won the race; the hold is now its
    PBL_LOG_DBG("Voice service not idle (state: %d), returning invalid session", s_state);
    pbl_mutex_unlock(&s_lock);
    return VOICE_SESSION_ID_INVALID;
  }
  mic_manager_set_dictation_active(true);

  // The previous result is dropped as the new session is for its starter only
  prv_free_result();
  s_result_task = pebble_task_get_current();

  // Released when the session ends
  if (!voice_speex_init()) {
    PBL_LOG_ERR("Failed to initialize Speex encoder");
    prv_reset();
    pbl_mutex_unlock(&s_lock);
    return VOICE_SESSION_ID_INVALID;
  }
  s_has_encoder = true;

  // Start new session generation and clear teardown guard
  s_session_generation++;
  if (PBL_UNLIKELY(s_session_generation == 0)) { // handle wrap-around (very unlikely)
    s_session_generation = 1;
  }
  s_teardown_in_progress = false;
  PBL_LOG_DBG("Setting state to StartSession");
  s_state = SessionState_StartSession;
  s_session_type = session_type;

  // check if we're being started from an app so we know to send the UUID when setting up a session
  s_from_app = ((pebble_task_get_current() == PebbleTask_App) &&
                !app_install_id_from_system(app_manager_get_current_app_id()));
  if (s_from_app) {
    s_app_uuid = app_manager_get_current_app_md()->uuid;
    char uuid_str[UUID_STRING_BUFFER_LENGTH];
    uuid_to_string(&s_app_uuid, uuid_str);
    PBL_LOG_DBG("Starting app-initiated voice dictation session for app %s", uuid_str);
  } else {
    PBL_LOG_DBG("Starting system-initiated voice dictation session");
  }

  // Set up communication session responsiveness for voice session
  voice_endpoint_set_fast_link(true);

  // Get Speex transfer info
  AudioTransferInfoSpeex transfer_info;
  voice_speex_get_transfer_info(&transfer_info);
  PBL_LOG_DBG("Got Speex transfer info: sample_rate=%" PRIu32 ", bit_rate=%" PRIu16
              ", frame_size=%" PRIu16,
              transfer_info.sample_rate, transfer_info.bit_rate, transfer_info.frame_size);

  PBL_LOG_DBG("Setting up audio endpoint transfer");
  s_session_id = audio_endpoint_setup_transfer(prv_audio_transfer_stopped_handler);
  if (s_session_id == AUDIO_ENDPOINT_SESSION_INVALID_ID) {
    PBL_LOG_WRN("Audio endpoint busy, not starting dictation");
    prv_teardown_session();
    prv_reset();
    pbl_mutex_unlock(&s_lock);
    return VOICE_SESSION_ID_INVALID;
  }
  PBL_LOG_DBG("Audio endpoint transfer setup complete with session_id=%d", s_session_id);

  PBL_LOG_INFO("Send session setup message. Session type: %d", session_type);
  PBL_LOG_DBG("Calling voice_endpoint_setup_session");
  voice_endpoint_setup_session(session_type, s_session_id, &transfer_info,
                               s_from_app ? &s_app_uuid : nullptr);

  s_timeout_generation = s_session_generation;
  pbl_delayed_work_cancel(&s_result_timeout);
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_setup_timeout,
                              PBL_MSEC(TIMEOUT_SESSION_SETUP));

  PBL_LOG_DBG("Audio transfer setup complete, handling subsystem started");
  prv_handle_subsystem_started(SessionState_AudioEndpointSetupReceived);

  pbl_mutex_unlock(&s_lock);
  return s_session_id;
}

// Calling this will end the recording, disable the mic and and stop the audio transfer session. We
// expect voice_handle_dictation_result to be called next with a dictation response
void voice_stop_dictation(VoiceSessionId session_id) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if ((s_state == SessionState_Idle) || (session_id != s_session_id) ||
      (session_id == VOICE_SESSION_ID_INVALID)) {
    goto unlock;
  }

  if (s_state != SessionState_Recording) {
    pbl_mutex_unlock(&s_lock);
    voice_cancel_dictation(session_id);
    return;
  }

  s_state = SessionState_Finishing;
  (void)pbl_work_submit(&pbl_sys_workq, &s_finish_work);

unlock:
  pbl_mutex_unlock(&s_lock);
}

void voice_cancel_dictation(VoiceSessionId session_id) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if ((session_id != s_session_id) || (session_id == VOICE_SESSION_ID_INVALID)) {
    goto unlock;
  }

  if (s_state != SessionState_Idle) {
    const bool running =
        pbl_work_is_running(&s_setup_timeout.work) || pbl_work_is_running(&s_result_timeout.work);
    prv_stop_timeouts();
    if (running) {
      // Timer callback in progress or already firing; invalidate generation so callback no-ops
      s_timeout_generation = 0;
      PBL_LOG_DBG("Timeout stop race (cancel), invalidating timeout generation");
    }
    s_teardown_in_progress = true;
    if (s_state == SessionState_StartSession ||
        s_state == SessionState_VoiceEndpointSetupReceived ||
        s_state == SessionState_AudioEndpointSetupReceived) {
      prv_cancel_early_session();
    } else if ((s_state == SessionState_Recording) || (s_state == SessionState_Finishing)) {
      prv_stop_recording();
    }
    prv_reset();
  }

unlock:
  pbl_mutex_unlock(&s_lock);
}

// This will trigger an event to be sent to the main task indicating success or failure to set up
// a session. If the session setup result was success, the microphone will be enabled and we'll
// start sending Speex encoded data via the audio endpoint to the phone. voice_stop_dictation will
// end the recording
void voice_handle_session_setup_result(VoiceEndpointResult result,
                                       VoiceEndpointSessionType session_type, bool app_initiated) {
  PBL_LOG_DBG("voice_handle_session_setup_result: result=%d, session_type=%d, app_initiated=%d",
              result, session_type, app_initiated);
  PBL_LOG_DBG("Current state: %d", s_state);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_state == SessionState_Idle) {
    PBL_LOG_DBG("State is Idle, ignoring session setup result");
    goto unlock;
  }

  bool has_error = true;

  if (s_state != SessionState_StartSession && s_state != SessionState_AudioEndpointSetupReceived &&
      s_state != SessionState_VoiceEndpointSetupReceived) {
    PBL_LOG_WRN("Session setup result received when not expected, state=%d", (int)s_state);
    VoiceEventType event_type = (s_state <= SessionState_StartSession)
                                    ? VoiceEventTypeSessionSetup
                                    : VoiceEventTypeSessionResult;
    prv_cancel_session();
    prv_send_event(event_type, VoiceStatusErrorGeneric);
    goto done;
  }

  // If we already received the voice endpoint setup, a duplicate is unexpected.
  // Log a warning and ignore it rather than asserting in prv_handle_subsystem_started().
  if (s_state == SessionState_VoiceEndpointSetupReceived) {
    PBL_LOG_WRN("Duplicate voice endpoint setup result received, ignoring");
    goto unlock;
  }

  if (session_type != s_session_type) {
    PBL_LOG_WRN("Session setup result for session type %d, requested %d", session_type,
                s_session_type);
    prv_cancel_session();
    prv_send_event(VoiceEventTypeSessionSetup, VoiceStatusErrorGeneric);
    goto done;
  }

  if (result != VoiceEndpointResultSuccess) {
    PBL_LOG_DBG("Session setup failed with result %d", result);
    prv_cancel_session();
    VoiceStatus status = prv_get_status_from_result(result);
    PBL_LOG_WRN("Error occurred setting up session: %d", result);
    prv_send_event(VoiceEventTypeSessionSetup, status);
    goto done;
  }

  if (app_initiated != s_from_app) {
    PBL_LOG_DBG("App initiated mismatch - received=%d, expected=%d", app_initiated, s_from_app);
    prv_cancel_session();
    if (app_initiated) {
      PBL_LOG_WRN(
          "Received session setup result for app initiated session when it "
          "was not expected");
    } else {
      PBL_LOG_WRN(
          "Received session setup result for non-app session when an app "
          "session result was expected");
    }
    prv_send_event(VoiceEventTypeSessionSetup, VoiceStatusErrorGeneric);
    goto done;
  }

  PBL_LOG_DBG("Session setup successful!");
  has_error = false;

done:
  if (has_error) {
    PBL_LOG_DBG("Session setup had errors, stopping timeout timer");
    prv_stop_timeouts();
  } else {
    PBL_LOG_DBG("Session setup complete, notifying voice endpoint subsystem started");
    prv_handle_subsystem_started(SessionState_VoiceEndpointSetupReceived);
  }
unlock:
  pbl_mutex_unlock(&s_lock);
}

static bool prv_get_string_size_cb(const TranscriptionWord *word, void *data) {
  size_t *size = data;
  *size += word->length + sizeof(char); // add 1 for space or null terminator
  return true;
}

static bool prv_build_string_cb(const TranscriptionWord *word, void *data) {
  char *sentence = data;

  // if the current word is a punctuation mark strip out backspace (phone app inserts backspace
  // before punctuation mark) and do not insert a space before the word
  if (word->data[0] == '\x08') {
    strncat(sentence, (char *)&word->data[1], word->length - 1);
  } else {
    // if this is not the beginning of the string, insert a space before the word
    if (strlen(sentence) != 0) {
      strcat(sentence, " ");
    }
    strncat(sentence, (char *)word->data, word->length);
  }

  return true;
}

static bool prv_handle_dictation_nlp_result_common(VoiceEndpointResult result,
                                                   AudioEndpointSessionId session_id,
                                                   bool app_initiated, Uuid *app_uuid) {
  if (s_state == SessionState_Idle) {
    return false;
  }

  // stop timer before changing state variable
  prv_stop_timeouts();

  if (s_state == SessionState_Finishing) {
    // The phone did not wait for the end of the recording
    prv_stop_recording();
  }

  if (s_state != SessionState_WaitForSessionResult) {
    // This handles erroneous replies from the phone app (sometimes the phone app sends a session
    // result immediately after we start streaming
    PBL_LOG_WRN(
        "Session result when not expected (result: %d, "
        "session_id: %d)",
        result, session_id);
    if (s_state == SessionState_Recording) {
      prv_stop_recording();
    } else {
      prv_cancel_recording();
    }
    VoiceEventType event_type = (s_state <= SessionState_StartSession)
                                    ? VoiceEventTypeSessionSetup
                                    : VoiceEventTypeSessionResult;
    prv_send_event(event_type, VoiceStatusErrorGeneric);
    return false;
  }

  if (s_session_id != session_id) {
    PBL_LOG_WRN(
        "Received session result for wrong session (Expected: "
        "%" PRIu16 "; Received: %" PRIu16,
        s_session_id, session_id);
    prv_send_event(VoiceEventTypeSessionResult, VoiceStatusErrorGeneric);
    return false;
  }

  if (result != VoiceEndpointResultSuccess) {
    VoiceStatus status = prv_get_status_from_result(result);
    PBL_LOG_WRN("Error occurred processing result: %d", result);
    prv_send_event(VoiceEventTypeSessionResult, status);
    return false;
  }

  // Make sure that if this is an app initiated session, we're expecting a response for an app
  // initiated session and that if this is an app initiated session, the app UUID matches the
  // expected UUID
  if ((app_initiated != s_from_app) || (s_from_app && !uuid_equal(&s_app_uuid, app_uuid))) {
    if (app_initiated) {
      PBL_LOG_WRN(
          "Received session result for app initiated session when a "
          "non-app session result was expected");
    } else {
      PBL_LOG_WRN(
          "Received session result for non-app session when an app "
          "session result was expected");
    }
    prv_send_event(VoiceEventTypeSessionResult, VoiceStatusErrorGeneric);
    return false;
  }

  return true;
}

// receiving this ends the session, sending an event to the main task with the result
void voice_handle_dictation_result(VoiceEndpointResult result, AudioEndpointSessionId session_id,
                                   Transcription *transcription, bool app_initiated,
                                   Uuid *app_uuid) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!prv_handle_dictation_nlp_result_common(result, session_id, app_initiated, app_uuid)) {
    goto unlock;
  }

  // Calculate size of string
  size_t sentence_size = 0;
  transcription_iterate_words(transcription->sentences[0].words,
                              transcription->sentences[0].word_count, prv_get_string_size_cb,
                              &sentence_size);

  prv_free_result();
  s_result = pbl_zalloc_check(sizeof(VoiceResult) + sentence_size);

  // TODO: Final UI will probably demand a more sophisticated input, but this service will be
  // updated to support additional features when the final UI is implemented
  // Build string by concatenating each word in the first sentence
  transcription_iterate_words(transcription->sentences[0].words,
                              transcription->sentences[0].word_count, prv_build_string_cb,
                              s_result->sentence);

  if (app_initiated) {
    char uuid_str[UUID_STRING_BUFFER_LENGTH];
    uuid_to_string(app_uuid, uuid_str);
    PBL_LOG_DBG("Transcription received (%" PRIu32 " B) for app %s", (uint32_t)sentence_size,
                uuid_str);
  } else {
    PBL_LOG_DBG("Transcription received (%" PRIu32 " B)", (uint32_t)sentence_size);
  }

  prv_send_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);

unlock:
  prv_reset();
  pbl_mutex_unlock(&s_lock);
}

// receiving this ends the session, sending an event to the main task with the result
void voice_handle_nlp_result(VoiceEndpointResult result, AudioEndpointSessionId session_id,
                             char *reminder, time_t timestamp) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  const bool app_initiated = false;
  Uuid *app_uuid = nullptr;
  if (!prv_handle_dictation_nlp_result_common(result, session_id, app_initiated, app_uuid)) {
    goto unlock;
  }

  const size_t sentence_size = strlen(reminder) + 1;
  prv_free_result();
  s_result = pbl_zalloc_check(sizeof(VoiceResult) + sentence_size);
  s_result->timestamp = timestamp;
  strncpy(s_result->sentence, reminder, sentence_size);

  prv_send_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);

unlock:
  prv_reset();
  pbl_mutex_unlock(&s_lock);
}

// The phone has switched to a different dictation service for the session in progress. Restart
// result timeout so the watch does not give up on the session.
void voice_handle_service_retry(AudioEndpointSessionId session_id, VoiceEndpointService service) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_state == SessionState_Idle) {
    PBL_LOG_WRN("Service retry received when no session was in progress");
    goto unlock;
  }

  if (s_session_id != session_id) {
    PBL_LOG_WRN("Service retry received for wrong session (Expected: %" PRIu16
                "; Received: %" PRIu16 ")",
                s_session_id, session_id);
    goto unlock;
  }

  if (s_state == SessionState_WaitForSessionResult) {
    if (pbl_work_is_running(&s_result_timeout.work)) {
      // The timeout is waiting for the lock and ends the session: do not schedule it again
      PBL_LOG_WRN("Service retry received as the result timeout fired, ignoring");
      goto unlock;
    }
    prv_start_result_timeout();
    s_timeout_generation = s_session_generation;
    PBL_LOG_DBG("Phone retrying dictation with service %u", (unsigned)service);

    pbl_wire_publish(&voice_chan,
                     voice_event_datum(VoiceEventTypeServiceRetry, VoiceStatusSuccess, service));
  } else {
    PBL_LOG_WRN("Service retry received when not waiting for a result, ignoring");
  }

unlock:
  pbl_mutex_unlock(&s_lock);
}

PBL_SYSCALL(VoiceSessionId, sys_voice_start_dictation,
            (VAL, VoiceEndpointSessionType, session_type)) {
  if ((session_type >= VoiceEndpointSessionTypeCount) ||
      (session_type == VoiceEndpointSessionTypeAudioStream)) {
    return AUDIO_ENDPOINT_SESSION_INVALID_ID;
  }
  // An installed app only gets the microphone while it is the app in the foreground
  const PebbleTask task = pebble_task_get_current();
  const bool installed_app =
      (task == PebbleTask_Worker) ||
      ((task == PebbleTask_App) && !app_install_id_from_system(app_manager_get_current_app_id()));
  if (installed_app && (mic_manager_check_app(task) != MicManagerAppOk)) {
    PBL_LOG_WRN("Dictation refused: app is not in the foreground");
    return AUDIO_ENDPOINT_SESSION_INVALID_ID;
  }
  return voice_start_dictation(session_type);
}

PBL_SYSCALL(void, sys_voice_stop_dictation, (VAL, VoiceSessionId, session_id)) {
  voice_stop_dictation(session_id);
}

PBL_SYSCALL(void, sys_voice_cancel_dictation, (VAL, VoiceSessionId, session_id)) {
  voice_cancel_dictation(session_id);
}

void voice_kill_app_session(PebbleTask task) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if ((task == PebbleTask_App) && s_from_app &&
      (s_session_id != AUDIO_ENDPOINT_SESSION_INVALID_ID)) {
    prv_cancel_session();
  }
  if (s_result_task == task) {
    // A result still to come is for no one
    prv_free_result();
    s_result_task = PebbleTask_Unknown;
  }
  pbl_mutex_unlock(&s_lock);
}

size_t voice_get_transcription(PebbleTask task, char *buffer, size_t buffer_size) {
  const bool copy = (buffer != nullptr) && (buffer_size > 0);
  size_t len = 0;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_result && (s_result_task == task)) {
    if (copy) {
      len = pbl_utf8_get_size_truncate(s_result->sentence, buffer_size);
      memcpy(buffer, s_result->sentence, len);
      buffer[len] = '\0';
    } else {
      len = strlen(s_result->sentence);
    }
  } else if (copy) {
    buffer[0] = '\0';
  }
  pbl_mutex_unlock(&s_lock);
  return len;
}

PBL_SYSCALL(size_t, sys_voice_get_transcription, (VAL, char *, buffer),
            (VAL, size_t, buffer_size)) {
  if (from_user && (buffer != nullptr) && (buffer_size > 0)) {
    pbl_syscall_verify_user(buffer, buffer_size);
  }
  return voice_get_transcription(pebble_task_get_current(), buffer, buffer_size);
}

uint32_t voice_get_timestamp(PebbleTask task) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  const uint32_t timestamp = (s_result && (s_result_task == task)) ? s_result->timestamp : 0;
  pbl_mutex_unlock(&s_lock);
  return timestamp;
}

PBL_SYSCALL(uint32_t, sys_voice_get_timestamp) {
  return voice_get_timestamp(pebble_task_get_current());
}
