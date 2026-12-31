/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "speech_end.h"

#include <string.h>

#include <pbl/pp/session.h>
#include <pbl/wire/wire.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/audio_endpoint.h>
#include <pebble/services/mic_manager.h>
#include <pebble/services/voice/voice.h>
#include <pebble/services/voice/voice_speex.h>
#include <pebble/services/voice_endpoint.h>
#include <pebble/syscalls.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_mutex.h>
#include <fake_pebble_tasks.h>
#include <fake_work.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <stubs_logging.h>

#define TIMEOUT_SESSION_SETUP  (8000)
#define TIMEOUT_SESSION_RESULT (15000)

#define AUDIO_SESSION_ID (0x2211)

// Notifications
////////////////////////////////////////////////////////////////

static int s_notify_count;
static void *s_last_datum;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  pbl_test_assert_ptr_eq(subscribers, &voice_chan);
  s_notify_count++;
  s_last_datum = data;
}

static bool prv_has_transcription(void) {
  return sys_voice_get_transcription(nullptr, 0) != 0;
}

static void prv_assert_transcription(const char *expected) {
  char buffer[32];
  pbl_test_assert_eq(sys_voice_get_transcription(nullptr, 0), strlen(expected));
  pbl_test_assert_eq(sys_voice_get_transcription(buffer, sizeof(buffer)), strlen(expected));
  pbl_test_assert_str_eq(buffer, expected);
}

FAKE_VOID_FUNC(audio_endpoint_add_frame, AudioEndpointSessionId, uint8_t *, uint8_t);
FAKE_VOID_FUNC(audio_endpoint_stop_transfer, AudioEndpointSessionId);
FAKE_VOID_FUNC(audio_endpoint_cancel_transfer, AudioEndpointSessionId);
FAKE_VALUE_FUNC(bool, mic_manager_acquire, MicClient, MicDataHandlerCB, void *, int16_t *, size_t,
                MicManagerPreemptedCb, void *);
FAKE_VOID_FUNC(mic_manager_release, MicClient);
FAKE_VOID_FUNC(mic_manager_set_dictation_active, bool);
FAKE_VOID_FUNC(voice_endpoint_setup_session, VoiceEndpointSessionType, AudioEndpointSessionId,
               AudioTransferInfoSpeex *, Uuid *);
FAKE_VOID_FUNC(voice_endpoint_set_fast_link, bool);
FAKE_VALUE_FUNC(bool, speech_end_init, SpeechEnd *);
FAKE_VOID_FUNC(speech_end_deinit, SpeechEnd *);
FAKE_VALUE_FUNC(SpeechEndResult, speech_end_process, SpeechEnd *, const int16_t *, size_t);

#define FAKES(FAKE)                      \
  FAKE(audio_endpoint_add_frame)         \
  FAKE(audio_endpoint_stop_transfer)     \
  FAKE(audio_endpoint_cancel_transfer)   \
  FAKE(mic_manager_acquire)              \
  FAKE(mic_manager_release)              \
  FAKE(mic_manager_set_dictation_active) \
  FAKE(voice_endpoint_setup_session)     \
  FAKE(voice_endpoint_set_fast_link)     \
  FAKE(speech_end_init)                  \
  FAKE(speech_end_deinit)                \
  FAKE(speech_end_process)

static AudioEndpointSessionId s_audio_session_id;
static AudioEndpointStopTransferCallback s_audio_stopped_cb;

AudioEndpointSessionId audio_endpoint_setup_transfer(AudioEndpointStopTransferCallback cb) {
  s_audio_stopped_cb = cb;
  return s_audio_session_id;
}

// App manager: the current app, when a test runs the service from an app
////////////////////////////////////////////////////////////////

#define APP_UUID                                                                               \
  UuidMake(0xa8, 0xc5, 0x63, 0x17, 0xa2, 0x89, 0x46, 0x5c, 0xbe, 0xf1, 0x5b, 0x98, 0x0d, 0xfd, \
           0xb0, 0x8a)

static const PebbleProcessMd s_app_md = {.uuid = APP_UUID};

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return &s_app_md;
}

AppInstallId app_manager_get_current_app_id(void) {
  return 1; // An installed app, not a system app
}

// Speex: pretend the encoder is always ready
////////////////////////////////////////////////////////////////

static int16_t s_frame_buffer[320];

bool voice_speex_is_initialized(void) {
  return true;
}

bool voice_speex_init(void) {
  return true;
}

void voice_speex_deinit(void) {
}

void voice_speex_get_transfer_info(AudioTransferInfoSpeex *info) {
  *info = (AudioTransferInfoSpeex){.sample_rate = 16000, .bit_rate = 12800, .frame_size = 320};
}

int voice_speex_get_frame_size(void) {
  return sizeof(s_frame_buffer) / sizeof(s_frame_buffer[0]);
}

int16_t *voice_speex_get_frame_buffer(void) {
  return s_frame_buffer;
}

static int s_encoded_size;

int voice_speex_encode_frame(int16_t *samples, uint8_t *encoded_data, size_t max_encoded_size) {
  return s_encoded_size;
}

// Helpers
////////////////////////////////////////////////////////////////

static VoiceSessionId s_session_id;

// The service runs one timeout at a time, so the next pending item is the one in progress
static bool prv_timeout_is_scheduled(void) {
  return fake_work_get_next() != nullptr;
}

static uint32_t prv_timeout_ms(void) {
  struct pbl_delayed_work *timeout = fake_work_get_next();
  pbl_test_assert(timeout != nullptr);
  return fake_work_timeout_ms(timeout);
}

static void prv_fire_timeout(void) {
  struct pbl_delayed_work *timeout = fake_work_get_next();
  pbl_test_assert(timeout != nullptr);
  fake_work_fire(timeout);
}

// Starts a system session. The audio endpoint is ready at once; the voice endpoint setup result
// is still pending, so the session setup timeout is running.
static void prv_start_session_of_type(VoiceEndpointSessionType type) {
  s_session_id = voice_start_dictation(type);
  pbl_test_assert_eq(s_session_id, AUDIO_SESSION_ID);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.call_count, 1);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.arg0_val, type);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.arg1_val, AUDIO_SESSION_ID);
  pbl_test_assert_eq(mic_manager_set_dictation_active_fake.arg0_val, true);

  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_SETUP);
}

static void prv_start_session(void) {
  prv_start_session_of_type(VoiceEndpointSessionTypeDictation);
}

// Completes the session setup: the session is recording and no timeout is running.
static void prv_start_recording(void) {
  prv_start_session();
  s_notify_count = 0;

  const bool from_app = (pebble_task_get_current() == PebbleTask_App);
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    from_app);
  pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 1);
  pbl_test_assert(!prv_timeout_is_scheduled());

  pbl_test_assert_eq(s_notify_count, 1);
  const VoiceEvent event = voice_event_from_datum(s_last_datum);
  pbl_test_assert_eq(event.type, VoiceEventTypeSessionSetup);
  pbl_test_assert_eq(event.status, VoiceStatusSuccess);
}

// Stops the recording: the session waits for the result and the result timeout is running.
static void prv_wait_for_result(void) {
  prv_start_recording();
  s_notify_count = 0;

  voice_stop_dictation(s_session_id);
  pbl_test_assert_eq(audio_endpoint_stop_transfer_fake.call_count, 1);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_RESULT);
  pbl_test_assert_eq(s_notify_count, 0);
}

static void prv_assert_retry_event(VoiceEndpointService service) {
  pbl_test_assert_eq(s_notify_count, 1);
  const VoiceEvent event = voice_event_from_datum(s_last_datum);
  pbl_test_assert_eq(event.session_id, s_session_id);
  pbl_test_assert_eq(event.type, VoiceEventTypeServiceRetry);
  pbl_test_assert_eq(event.status, VoiceStatusSuccess);
  pbl_test_assert_eq(event.service, service);
  pbl_test_assert(!prv_has_transcription());
}

static void prv_assert_event(VoiceEventType type, VoiceStatus status) {
  pbl_test_assert_eq(s_notify_count, 1);
  const VoiceEvent event = voice_event_from_datum(s_last_datum);
  pbl_test_assert_eq(event.type, type);
  pbl_test_assert_eq(event.status, status);
}

static void prv_assert_timeout_event(VoiceEventType type) {
  prv_assert_event(type, VoiceStatusTimeout);
  pbl_test_assert_eq(voice_event_from_datum(s_last_datum).session_id, s_session_id);
  pbl_test_assert(!prv_has_transcription());
}

// The session was torn down and the service is idle: a new session can start.
static void prv_assert_idle(void) {
  pbl_test_assert_eq(mic_manager_set_dictation_active_fake.arg0_val, false);
  pbl_test_assert(!prv_timeout_is_scheduled());
  const int setup_calls = voice_endpoint_setup_session_fake.call_count;
  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeDictation), AUDIO_SESSION_ID);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.call_count, setup_calls + 1);
  voice_cancel_dictation(AUDIO_SESSION_ID);
}

// Packed transcription: one sentence, "Hello world!" with a backspace before the punctuation
static const uint8_t s_transcription[] = {
  0x01,                                         // Transcription type: sentence list
  0x01,                                         // Sentence count
  0x03, 0x00,                                   // Word count
  85,   0x05, 0x00, 'H',    'e', 'l', 'l', 'o', // Word #1: confidence, length, data
  74,   0x05, 0x00, 'w',    'o', 'r', 'l', 'd', // Word #2
  90,   0x02, 0x00, '\x08', '!',                // Word #3: punctuation
};

// Setup and teardown
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(voice) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  mic_manager_acquire_fake.return_val = true;

  s_notify_count = 0;
  s_last_datum = nullptr;
  stub_pebble_tasks_set_current(PebbleTask_Main);
  s_audio_session_id = AUDIO_SESSION_ID;
  s_audio_stopped_cb = nullptr;
  s_encoded_size = 0;
  s_session_id = VOICE_SESSION_ID_INVALID;
}

PBL_TEST_TEARDOWN(voice) {
  // Leave the service idle for the next test
  fake_work_set_running(nullptr);
  mic_manager_acquire_fake.return_val = true;
  s_audio_session_id = AUDIO_SESSION_ID;
  voice_cancel_dictation(s_session_id);
  prv_assert_idle();
  fake_work_cleanup();
  fake_mutex_assert_all_unlocked();
  fake_mutex_reset(true);
}

// Tests: session setup
////////////////////////////////////////////////////////////////

PBL_TEST(voice, start_rejects_invalid_session_type) {
  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeAudioStream),
                     VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeCount),
                     VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.call_count, 0);
  pbl_test_assert_eq(mic_manager_set_dictation_active_fake.call_count, 0);
}

PBL_TEST(voice, start_rejected_while_session_in_progress) {
  prv_start_session();

  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeDictation),
                     VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeCommand),
                     VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.call_count, 1);

  // The first session is still waiting for its setup result
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_SETUP);
}

PBL_TEST(voice, start_fails_when_audio_endpoint_busy) {
  s_audio_session_id = AUDIO_ENDPOINT_SESSION_INVALID_ID;

  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeDictation),
                     VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(voice_endpoint_setup_session_fake.call_count, 0);
  pbl_test_assert_eq(s_notify_count, 0);

  // The service is idle again, not stuck holding the mic
  s_audio_session_id = AUDIO_SESSION_ID;
  prv_assert_idle();
}

PBL_TEST(voice, start_from_app_sends_app_uuid) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  prv_start_session();

  const Uuid app_uuid = APP_UUID;
  pbl_test_assert(voice_endpoint_setup_session_fake.arg3_val != nullptr);
  pbl_test_assert(uuid_equal(voice_endpoint_setup_session_fake.arg3_val, &app_uuid));

  // A setup result for a system session does not match the app session
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    false);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 0);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 0);
  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionSetup);
  prv_assert_idle();
}

PBL_TEST(voice, start_from_system_sends_no_uuid) {
  prv_start_session();
  pbl_test_assert_ptr_eq(voice_endpoint_setup_session_fake.arg3_val, nullptr);
}

PBL_TEST(voice, setup_result_starts_recording) {
  prv_start_recording();

  // The mic was taken for dictation with the encoder's frame buffer
  pbl_test_assert_eq(mic_manager_acquire_fake.arg0_val, MicClientVoiceDictation);
  pbl_test_assert_ptr_eq(mic_manager_acquire_fake.arg3_val, s_frame_buffer);
  pbl_test_assert_eq(mic_manager_acquire_fake.arg4_val, voice_speex_get_frame_size());
}

PBL_TEST(voice, setup_result_failure_cancels_session) {
  const struct {
    VoiceEndpointResult result;
    VoiceStatus status;
  } cases[] = {
    {VoiceEndpointResultFailServiceUnavailable, VoiceStatusErrorConnectivity},
    {VoiceEndpointResultFailDisabled, VoiceStatusErrorDisabled},
    {VoiceEndpointResultFailInvalidRecognizerResponse, VoiceStatusRecognizerResponseError},
    {VoiceEndpointResultFailTimeout, VoiceStatusErrorGeneric},
    {VoiceEndpointResultFailRecognizerError, VoiceStatusErrorGeneric},
    {VoiceEndpointResultFailInvalidMessage, VoiceStatusErrorGeneric},
  };

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    RESET_FAKE(voice_endpoint_setup_session);
    s_notify_count = 0;
    prv_start_session();

    voice_handle_session_setup_result(cases[i].result, VoiceEndpointSessionTypeDictation, false);
    prv_assert_event(VoiceEventTypeSessionSetup, cases[i].status);
    pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 0);
    pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, i + 1);
    pbl_test_assert(!prv_timeout_is_scheduled());
    pbl_test_assert_eq(mic_manager_set_dictation_active_fake.arg0_val, false);
  }
}

PBL_TEST(voice, setup_result_for_other_session_type_cancels_session) {
  prv_start_session();

  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeCommand,
                                    false);
  prv_assert_event(VoiceEventTypeSessionSetup, VoiceStatusErrorGeneric);
  pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 0);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 1);
  prv_assert_idle();
}

PBL_TEST(voice, setup_result_fails_when_mic_unavailable) {
  prv_start_session();
  mic_manager_acquire_fake.return_val = false;

  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    false);
  pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 1);
  prv_assert_event(VoiceEventTypeSessionSetup, VoiceStatusErrorGeneric);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 1);
  prv_assert_idle();
}

PBL_TEST(voice, setup_result_ignored_when_idle) {
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    false);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 0);
}

PBL_TEST(voice, setup_result_while_recording_ends_session) {
  prv_start_recording();
  s_notify_count = 0;

  // A second setup result is unexpected: the session is dropped as a failed result
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    false);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusErrorGeneric);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 1);
  prv_assert_idle();
}

PBL_TEST(voice, setup_timeout_cancels_session) {
  prv_start_session();

  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionSetup);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 1);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  prv_assert_idle();

  // A late setup result finds no session
  s_notify_count = 0;
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    false);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert_eq(mic_manager_acquire_fake.call_count, 0);
}

// Tests: recording
////////////////////////////////////////////////////////////////

PBL_TEST(voice, audio_frames_are_encoded_and_sent) {
  prv_start_recording();
  MicDataHandlerCB handler = mic_manager_acquire_fake.arg1_val;
  void *context = mic_manager_acquire_fake.arg2_val;
  pbl_test_assert(handler != nullptr);

  s_encoded_size = 42;
  handler(s_frame_buffer, voice_speex_get_frame_size(), context);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.call_count, 1);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.arg0_val, AUDIO_SESSION_ID);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.arg2_val, 42);

  // A short frame is dropped
  handler(s_frame_buffer, voice_speex_get_frame_size() - 1, context);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.call_count, 1);

  // A frame the encoder rejects is dropped
  s_encoded_size = 0;
  handler(s_frame_buffer, voice_speex_get_frame_size(), context);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.call_count, 1);

  // Audio arriving after the recording stopped is dropped
  s_encoded_size = 42;
  voice_stop_dictation(s_session_id);
  handler(s_frame_buffer, voice_speex_get_frame_size(), context);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.call_count, 1);
}

PBL_TEST(voice, speech_is_reported) {
  prv_start_recording();
  MicDataHandlerCB handler = mic_manager_acquire_fake.arg1_val;
  s_notify_count = 0;

  speech_end_process_fake.return_val = SpeechEndResultSpeech;
  handler(s_frame_buffer, voice_speex_get_frame_size(), nullptr);
  prv_assert_event(VoiceEventTypeSpeechDetected, VoiceStatusSuccess);
}

PBL_TEST(voice, end_of_speech_is_reported) {
  prv_start_recording();
  pbl_test_assert_eq(speech_end_init_fake.call_count, 1);
  MicDataHandlerCB handler = mic_manager_acquire_fake.arg1_val;
  s_encoded_size = 42;
  s_notify_count = 0;

  handler(s_frame_buffer, voice_speex_get_frame_size(), nullptr);
  pbl_test_assert_eq(s_notify_count, 0);

  // The speech ended: the UI is told, and the frame is still sent
  speech_end_process_fake.return_val = SpeechEndResultEnd;
  handler(s_frame_buffer, voice_speex_get_frame_size(), nullptr);
  prv_assert_event(VoiceEventTypeSilenceDetected, VoiceStatusSuccess);
  pbl_test_assert_eq(audio_endpoint_add_frame_fake.call_count, 2);

  // Once the recording stopped, the detector is gone and audio is not looked at
  speech_end_deinit_fake.call_count = 0;
  voice_stop_dictation(s_session_id);
  pbl_test_assert_eq(speech_end_deinit_fake.call_count, 1);
  handler(s_frame_buffer, voice_speex_get_frame_size(), nullptr);
  pbl_test_assert_eq(speech_end_process_fake.call_count, 2);
  pbl_test_assert_eq(s_notify_count, 1);
}

PBL_TEST(voice, phone_stops_transfer_while_recording) {
  prv_start_recording();
  s_notify_count = 0;
  pbl_test_assert(s_audio_stopped_cb != nullptr);

  // Another session is not ours
  s_audio_stopped_cb(AUDIO_SESSION_ID + 1);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 0);

  // The phone ended the transfer: the recording stops and the result is awaited
  s_audio_stopped_cb(AUDIO_SESSION_ID);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert_eq(audio_endpoint_stop_transfer_fake.call_count, 1);
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_RESULT);
  pbl_test_assert_eq(s_notify_count, 0);

  // Repeated stops are ignored
  s_audio_stopped_cb(AUDIO_SESSION_ID);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
}

PBL_TEST(voice, stop_before_recording_cancels_session) {
  prv_start_session();

  voice_stop_dictation(s_session_id);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 1);
  pbl_test_assert_eq(audio_endpoint_stop_transfer_fake.call_count, 0);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 0);
  pbl_test_assert_eq(s_notify_count, 0);
  prv_assert_idle();
}

PBL_TEST(voice, stop_and_cancel_ignore_other_sessions) {
  prv_start_recording();

  voice_stop_dictation(AUDIO_SESSION_ID + 1);
  voice_stop_dictation(VOICE_SESSION_ID_INVALID);
  voice_cancel_dictation(AUDIO_SESSION_ID + 1);
  voice_cancel_dictation(VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 0);
  pbl_test_assert_eq(audio_endpoint_stop_transfer_fake.call_count, 0);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 0);
  pbl_test_assert(!prv_timeout_is_scheduled());
}

PBL_TEST(voice, cancel_while_recording) {
  prv_start_recording();
  s_notify_count = 0;

  voice_cancel_dictation(s_session_id);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert_eq(audio_endpoint_stop_transfer_fake.call_count, 1);
  pbl_test_assert_eq(s_notify_count, 0);
  prv_assert_idle();
}

PBL_TEST(voice, cancel_while_waiting_for_result) {
  prv_wait_for_result();

  voice_cancel_dictation(s_session_id);
  pbl_test_assert(!prv_timeout_is_scheduled());
  pbl_test_assert_eq(s_notify_count, 0);
  prv_assert_idle();

  // The result the phone still sends finds no session
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
}

// Tests: results
////////////////////////////////////////////////////////////////

PBL_TEST(voice, dictation_result_builds_sentence) {
  prv_wait_for_result();

  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);
  prv_assert_transcription("Hello world!");

  pbl_test_assert(!prv_timeout_is_scheduled());
  prv_assert_idle();
}

PBL_TEST(voice, dictation_result_only_for_the_starting_task) {
  prv_wait_for_result();

  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);
  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(!prv_has_transcription());
  char buffer[8] = "x";
  pbl_test_assert_eq(sys_voice_get_transcription(buffer, sizeof(buffer)), 0);
  pbl_test_assert_str_eq(buffer, "");
  stub_pebble_tasks_set_current(PebbleTask_Main);
  prv_assert_transcription("Hello world!");

  // The next session drops it
  prv_assert_idle();
  pbl_test_assert(!prv_has_transcription());
}

PBL_TEST(voice, dictation_result_dropped_when_its_worker_exits) {
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  prv_wait_for_result();

  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  prv_assert_transcription("Hello world!");

  // The next worker does not get it
  voice_kill_app_session(PebbleTask_Worker);
  pbl_test_assert(!prv_has_transcription());
}

PBL_TEST(voice, dictation_result_failure) {
  prv_wait_for_result();

  voice_handle_dictation_result(VoiceEndpointResultFailServiceUnavailable, AUDIO_SESSION_ID,
                                nullptr, false, nullptr);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusErrorConnectivity);
  pbl_test_assert(!prv_has_transcription());
  pbl_test_assert(!prv_timeout_is_scheduled());
  prv_assert_idle();
}

PBL_TEST(voice, dictation_result_for_wrong_session_is_ignored) {
  prv_wait_for_result();

  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID + 1,
                                (Transcription *)s_transcription, false, nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert(!prv_has_transcription());
  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionResult);
}

PBL_TEST(voice, system_reply_preempts_pending_app_result) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  prv_wait_for_result();
  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeDictation),
                     VOICE_SESSION_ID_INVALID);
  stub_pebble_tasks_set_current(PebbleTask_Main);
  s_audio_session_id = AUDIO_SESSION_ID + 0x100;
  s_session_id = voice_start_dictation(VoiceEndpointSessionTypeDictation);
  pbl_test_assert_eq(s_session_id, s_audio_session_id);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSystemAborted);
  pbl_test_assert_eq(voice_event_from_datum(s_last_datum).session_id, AUDIO_SESSION_ID);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert_ptr_eq(voice_endpoint_setup_session_fake.arg3_val, nullptr);

  s_notify_count = 0;
  voice_cancel_dictation(AUDIO_SESSION_ID);
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    true);
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID, nullptr, true,
                                nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_SETUP);
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeDictation,
                                    false);
  prv_assert_event(VoiceEventTypeSessionSetup, VoiceStatusSuccess);
  pbl_test_assert_eq(voice_event_from_datum(s_last_datum).session_id, s_session_id);
  voice_stop_dictation(s_session_id);
  s_notify_count = 0;
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID, nullptr, true,
                                nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_RESULT);
  voice_handle_dictation_result(VoiceEndpointResultSuccess, s_session_id,
                                (Transcription *)s_transcription, false, nullptr);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);
  prv_assert_transcription("Hello world!");
}

PBL_TEST(voice, old_result_timeout_does_not_abort_system_reply_setup) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  prv_wait_for_result();
  struct pbl_delayed_work *old_timeout = fake_work_get_next();
  pbl_test_assert(old_timeout != nullptr);
  fake_work_set_running(old_timeout);

  stub_pebble_tasks_set_current(PebbleTask_Main);
  s_audio_session_id = AUDIO_SESSION_ID + 1;
  s_session_id = voice_start_dictation(VoiceEndpointSessionTypeDictation);
  pbl_test_assert_eq(s_session_id, s_audio_session_id);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSystemAborted);

  // The old timeout was already waiting on the lock when the reply started.
  s_notify_count = 0;
  old_timeout->work.fn(&old_timeout->work);
  fake_work_set_running(nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_SETUP);
  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionSetup);
}

PBL_TEST(voice, system_reply_cannot_preempt_app_recording) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  prv_start_recording();
  stub_pebble_tasks_set_current(PebbleTask_Main);
  pbl_test_assert_eq(voice_start_dictation(VoiceEndpointSessionTypeDictation),
                     VOICE_SESSION_ID_INVALID);
  pbl_test_assert_eq(s_notify_count, 1);
}

PBL_TEST(voice, dictation_result_for_app_session_requires_matching_app) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  prv_wait_for_result();

  // A result for a system session, or for another app, is not ours
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusErrorGeneric);
  prv_assert_idle();

  RESET_FAKE(voice_endpoint_setup_session);
  RESET_FAKE(mic_manager_acquire);
  RESET_FAKE(mic_manager_release);
  RESET_FAKE(audio_endpoint_stop_transfer);
  mic_manager_acquire_fake.return_val = true;
  s_notify_count = 0;
  prv_wait_for_result();
  Uuid other_uuid = UUID_INVALID;
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, true, &other_uuid);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusErrorGeneric);
  prv_assert_idle();

  // Our app's result is delivered
  RESET_FAKE(voice_endpoint_setup_session);
  RESET_FAKE(mic_manager_acquire);
  RESET_FAKE(mic_manager_release);
  RESET_FAKE(audio_endpoint_stop_transfer);
  mic_manager_acquire_fake.return_val = true;
  s_notify_count = 0;
  prv_wait_for_result();
  Uuid app_uuid = APP_UUID;
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, true, &app_uuid);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);
  prv_assert_transcription("Hello world!");
}

PBL_TEST(voice, dictation_result_while_recording_ends_session) {
  prv_start_recording();
  s_notify_count = 0;

  // The phone answered before the recording stopped: stop it and report the failure
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusErrorGeneric);
  pbl_test_assert(!prv_has_transcription());
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert_eq(audio_endpoint_stop_transfer_fake.call_count, 1);
  prv_assert_idle();
}

PBL_TEST(voice, dictation_result_ignored_when_idle) {
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
}

PBL_TEST(voice, nlp_result_carries_reminder_and_timestamp) {
  prv_start_session_of_type(VoiceEndpointSessionTypeNLP);
  voice_handle_session_setup_result(VoiceEndpointResultSuccess, VoiceEndpointSessionTypeNLP, false);
  voice_stop_dictation(s_session_id);
  s_notify_count = 0;

  char reminder[] = "Call Phil";
  voice_handle_nlp_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID, reminder, 0x574617E8);
  prv_assert_event(VoiceEventTypeSessionResult, VoiceStatusSuccess);
  prv_assert_transcription("Call Phil");
  pbl_test_assert_eq(sys_voice_get_timestamp(), 0x574617E8);

  pbl_test_assert(!prv_timeout_is_scheduled());
  prv_assert_idle();
}

PBL_TEST(voice, result_timeout_ends_session) {
  prv_wait_for_result();

  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionResult);
  prv_assert_idle();

  // The result arriving after the timeout finds no session
  s_notify_count = 0;
  voice_handle_dictation_result(VoiceEndpointResultSuccess, AUDIO_SESSION_ID,
                                (Transcription *)s_transcription, false, nullptr);
  pbl_test_assert_eq(s_notify_count, 0);
}

// Tests: service retry
////////////////////////////////////////////////////////////////

PBL_TEST(voice, service_retry_restarts_result_timeout) {
  prv_wait_for_result();
  const int start_calls = s_fake_work_num_arm_calls;

  // The phone switches to another service: the result timeout starts over, the UI is told
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls + 1);
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_RESULT);
  prv_assert_retry_event(VoiceEndpointServiceOffline);

  // Each retry does the same
  s_notify_count = 0;
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOnline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls + 2);
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_RESULT);
  prv_assert_retry_event(VoiceEndpointServiceOnline);

  // The restarted timeout still ends the session when the retry does not produce a result
  s_notify_count = 0;
  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionResult);
  pbl_test_assert_eq(mic_manager_set_dictation_active_fake.arg0_val, false);
}

PBL_TEST(voice, service_retry_ignored_while_timeout_fires) {
  prv_wait_for_result();
  const int start_calls = s_fake_work_num_arm_calls;

  // The result timeout is already running, blocked on the service lock: the retry must not
  // schedule it again behind it or tell the UI about a session that is about to end
  fake_work_set_running(fake_work_get_next());
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls);
  pbl_test_assert_eq(s_notify_count, 0);
  fake_work_set_running(nullptr);

  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionResult);
  pbl_test_assert(!prv_timeout_is_scheduled());
}

PBL_TEST(voice, service_retry_ignored_while_recording) {
  prv_start_recording();
  s_notify_count = 0;
  const int start_calls = s_fake_work_num_arm_calls;

  // No phone-side timeout runs while recording: nothing to restart, nothing to show
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls);
  pbl_test_assert(!prv_timeout_is_scheduled());
  pbl_test_assert_eq(s_notify_count, 0);

  // The recording carries on as before
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 0);
  voice_stop_dictation(s_session_id);
  pbl_test_assert_eq(mic_manager_release_fake.call_count, 1);
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_RESULT);
}

PBL_TEST(voice, service_retry_ignored_during_setup) {
  prv_start_session();
  const int start_calls = s_fake_work_num_arm_calls;

  // The session setup timeout is left alone
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls);
  pbl_test_assert(prv_timeout_is_scheduled());
  pbl_test_assert_eq(prv_timeout_ms(), TIMEOUT_SESSION_SETUP);
  pbl_test_assert_eq(s_notify_count, 0);

  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionSetup);
  pbl_test_assert_eq(audio_endpoint_cancel_transfer_fake.call_count, 1);
}

PBL_TEST(voice, service_retry_ignored_for_wrong_session) {
  prv_wait_for_result();
  const int start_calls = s_fake_work_num_arm_calls;

  voice_handle_service_retry(AUDIO_SESSION_ID + 1, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls);
  pbl_test_assert_eq(s_notify_count, 0);

  // The session in progress is unaffected
  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls + 1);
  prv_assert_retry_event(VoiceEndpointServiceOffline);
}

PBL_TEST(voice, service_retry_ignored_when_idle) {
  const int start_calls = s_fake_work_num_arm_calls;

  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls);
  pbl_test_assert_eq(s_notify_count, 0);
}

PBL_TEST(voice, service_retry_ignored_after_session_ends) {
  prv_wait_for_result();

  // The session timed out: a late retry from the phone must not revive it
  prv_fire_timeout();
  prv_assert_timeout_event(VoiceEventTypeSessionResult);
  s_notify_count = 0;
  const int start_calls = s_fake_work_num_arm_calls;

  voice_handle_service_retry(AUDIO_SESSION_ID, VoiceEndpointServiceOffline);
  pbl_test_assert_eq(s_fake_work_num_arm_calls, start_calls);
  pbl_test_assert(!prv_timeout_is_scheduled());
  pbl_test_assert_eq(s_notify_count, 0);
}
