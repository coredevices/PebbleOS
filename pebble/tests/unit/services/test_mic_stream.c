/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/session.h>
#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/audio_endpoint.h>
#include <pebble/services/mic_manager.h>
#include <pebble/services/mic_stream.h>
#include <pebble/services/voice/voice_speex.h>
#include <pebble/services/voice_endpoint.h>
#include <pebble/ui/modals/modal_manager.h>
#include <services/mic_manager/mic_source.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_mutex.h>
#include <fake_pbl_malloc.h>
#include <fake_work.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <stubs_logging.h>

// Notifications
////////////////////////////////////////////////////////////////

static uint32_t s_notify_count;
static void *s_last_datum;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &mic_stream_chan) {
    s_notify_count++;
    s_last_datum = data;
  }
}

// Current app
////////////////////////////////////////////////////////////////

static PebbleProcessMd s_md = {.is_unprivileged = true};

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return &s_md;
}

AppInstallId app_manager_get_current_app_id(void) {
  return 1;
}

bool app_install_id_from_system(AppInstallId id) {
  return (id < 0);
}

static bool s_no_phone;

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_no_phone ? nullptr : (struct pbl_pp_session *)1;
}

static bool s_watchface_running;
bool app_manager_is_watchface_running(void) {
  return s_watchface_running;
}

static bool s_modal_focused;

bool modal_manager_get_enabled(void) {
  return true;
}

ModalProperty modal_manager_get_properties(void) {
  return s_modal_focused ? ModalProperty_Exists : ModalPropertyDefault;
}

// Fake Speex encoder and endpoints
////////////////////////////////////////////////////////////////

#define FAKE_FRAME_SAMPLES (320)

static int s_speex_users;
static bool s_speex_init_fails;
static int s_encode_count;

bool voice_speex_is_initialized(void) {
  return s_speex_users > 0;
}

bool voice_speex_init(void) {
  if (s_speex_init_fails) {
    return false;
  }
  s_speex_users++;
  return true;
}

void voice_speex_deinit(void) {
  pbl_test_assert(s_speex_users > 0);
  s_speex_users--;
}

int voice_speex_get_frame_size(void) {
  return FAKE_FRAME_SAMPLES;
}

void voice_speex_get_transfer_info(AudioTransferInfoSpeex *info) {
  *info = (AudioTransferInfoSpeex){.sample_rate = 16000, .frame_size = FAKE_FRAME_SAMPLES};
}

int voice_speex_encode_frame(int16_t *samples, uint8_t *encoded_data, size_t max_encoded_size) {
  pbl_test_assert(s_speex_users > 0);
  s_encode_count++;
  encoded_data[0] = (uint8_t)samples[0];
  return 25;
}

static AudioEndpointStopTransferCallback s_transfer_stop_cb;
static AudioEndpointSessionId s_transfer_session;
static int s_frames_sent;
static uint8_t s_last_frame_byte;
static int s_transfer_stopped_count;
static int s_transfer_cancelled_count;
static bool s_transfer_busy;

AudioEndpointSessionId audio_endpoint_setup_transfer(AudioEndpointStopTransferCallback stop_cb) {
  if (s_transfer_busy) {
    return AUDIO_ENDPOINT_SESSION_INVALID_ID;
  }
  s_transfer_stop_cb = stop_cb;
  return ++s_transfer_session;
}

void audio_endpoint_add_frame(AudioEndpointSessionId session_id, uint8_t *frame,
                              uint8_t frame_size) {
  pbl_test_assert_eq(session_id, s_transfer_session);
  pbl_test_assert_eq(frame_size, 25);
  s_frames_sent++;
  s_last_frame_byte = frame[0];
}

void audio_endpoint_stop_transfer(AudioEndpointSessionId session_id) {
  pbl_test_assert_eq(session_id, s_transfer_session);
  s_transfer_stopped_count++;
}

void audio_endpoint_cancel_transfer(AudioEndpointSessionId session_id) {
  pbl_test_assert_eq(session_id, s_transfer_session);
  s_transfer_cancelled_count++;
}

static int s_setup_sessions;
static VoiceEndpointSessionType s_setup_type;
static bool s_setup_had_uuid;

void voice_endpoint_setup_session(VoiceEndpointSessionType session_type,
                                  AudioEndpointSessionId session_id, AudioTransferInfoSpeex *info,
                                  Uuid *app_uuid) {
  s_setup_sessions++;
  s_setup_type = session_type;
  s_setup_had_uuid = (app_uuid != nullptr);
  pbl_test_assert_eq(info->frame_size, FAKE_FRAME_SAMPLES);
  pbl_test_assert_eq(session_id, s_transfer_session);
}

// Fake mic source, driven by the tests
////////////////////////////////////////////////////////////////

static bool s_mic_running;
static MicDataHandlerCB s_mic_handler;
static void *s_mic_context;
static int16_t *s_mic_buffer;
static size_t s_mic_buffer_len;

bool mic_source_start(MicDataHandlerCB data_handler, void *context, int16_t *audio_buffer,
                      size_t audio_buffer_len) {
  if (s_mic_running) {
    return false;
  }
  s_mic_running = true;
  s_mic_handler = data_handler;
  s_mic_context = context;
  s_mic_buffer = audio_buffer;
  s_mic_buffer_len = audio_buffer_len;
  return true;
}

static int16_t s_dictation_buffer[FAKE_FRAME_SAMPLES];

bool mic_source_set_gain(int32_t gain_mdb) {
  return true;
}

void mic_source_stop(void) {
  // The source owns the buffer until mic_source_stop() returns
  if (s_mic_running && (s_mic_buffer != s_dictation_buffer)) {
    pbl_test_assert(fake_pbl_malloc_contains(s_mic_buffer));
  }
  s_mic_running = false;
  s_mic_handler = nullptr;
}

//! Simulates the driver delivering one chunk of `value`-filled samples on SysWorkq.
static void prv_deliver_chunk(int16_t value) {
  pbl_test_assert(s_mic_running);
  for (size_t i = 0; i < s_mic_buffer_len; i++) {
    s_mic_buffer[i] = value;
  }
  s_mic_handler(s_mic_buffer, s_mic_buffer_len, s_mic_context);
}

// Dictation, used to test preemption
////////////////////////////////////////////////////////////////
static void prv_dictation_handler(int16_t *samples, size_t sample_count, void *context) {
}

static bool prv_start_dictation(void) {
  return mic_manager_acquire(MicClientVoiceDictation, prv_dictation_handler, nullptr,
                             s_dictation_buffer, FAKE_FRAME_SAMPLES, nullptr, nullptr);
}

// Helpers
////////////////////////////////////////////////////////////////

static uint32_t s_stream_id;

static void prv_assert_stopped_event(MicStreamServiceStopReason reason) {
  pbl_test_assert_eq(mic_stream_event_type(s_last_datum), MicStreamEventStopped);
  pbl_test_assert_eq(mic_stream_event_stop_reason(s_last_datum), reason);
  pbl_test_assert_eq(mic_stream_event_stream_id(s_last_datum), s_stream_id);
}

static void prv_start_ok(void) {
  pbl_test_assert_eq(MicStreamServiceStartOk,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  pbl_test_assert(mic_stream_service_is_active());
  // Session requested, mic not started until the phone answers
  pbl_test_assert_eq(1, s_setup_sessions);
  pbl_test_assert_eq(s_setup_type, VoiceEndpointSessionTypeAudioStream);
  pbl_test_assert(!s_mic_running);
  // Reserved so no other app takes the mic meanwhile
  pbl_test_assert(mic_manager_is_busy());
  pbl_test_assert_eq(0, s_notify_count);
}

static void prv_start_and_accept(void) {
  prv_start_ok();
  mic_stream_service_handle_setup_result(s_transfer_session, VoiceEndpointResultSuccess);
  pbl_test_assert(s_mic_running);
}

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(mic_stream) {
  s_notify_count = 0;
  s_last_datum = nullptr;
  fake_mutex_reset(false);
  fake_pbl_malloc_clear_tracking();
  s_md = (PebbleProcessMd){.is_unprivileged = true};
  s_watchface_running = false;
  s_no_phone = false;
  s_modal_focused = false;
  s_speex_users = 0;
  s_speex_init_fails = false;
  s_encode_count = 0;
  s_mic_running = false;
  s_mic_handler = nullptr;
  s_transfer_stop_cb = nullptr;
  s_frames_sent = 0;
  s_transfer_stopped_count = 0;
  s_transfer_cancelled_count = 0;
  s_transfer_busy = false;
  s_stream_id = 0;
  s_setup_sessions = 0;
  s_setup_had_uuid = false;
  fake_work_cleanup();
  mic_manager_init();
  mic_stream_service_init();
}

PBL_TEST_TEARDOWN(mic_stream) {
  mic_stream_service_stop(PebbleTask_App);
  mic_manager_release(MicClientVoiceDictation);
  fake_mutex_assert_all_unlocked();
  fake_work_cleanup();
  fake_pbl_malloc_check_net_allocs();
  // Every stream releases the encoder it took
  pbl_test_assert_eq(0, s_speex_users);
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(mic_stream, start_refusals) {
  pbl_test_assert_eq(MicStreamServiceStartErrNotForeground,
                     mic_stream_service_start(PebbleTask_Worker, &s_stream_id));

  s_modal_focused = true;
  pbl_test_assert_eq(MicStreamServiceStartErrNotForeground,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  s_modal_focused = false;

  s_watchface_running = true;
  pbl_test_assert_eq(MicStreamServiceStartErrWatchface,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  s_watchface_running = false;

  pbl_test_assert(prv_start_dictation());
  pbl_test_assert_eq(MicStreamServiceStartErrBusy,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  mic_manager_release(MicClientVoiceDictation);

  s_speex_init_fails = true;
  pbl_test_assert_eq(MicStreamServiceStartErrNoMemory,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  s_speex_init_fails = false;

  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!mic_manager_is_busy());
  pbl_test_assert_eq(0, s_setup_sessions);
  pbl_test_assert_eq(0, s_notify_count);
}

PBL_TEST(mic_stream, setup_and_data) {
  prv_start_ok();
  pbl_test_assert(s_setup_had_uuid); // a third-party app tags the session with its UUID
  pbl_test_assert_eq(MicStreamServiceStartErrBusy,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));

  mic_stream_service_handle_setup_result(s_transfer_session, VoiceEndpointResultSuccess);
  pbl_test_assert(s_mic_running);
  pbl_test_assert_eq(FAKE_FRAME_SAMPLES, s_mic_buffer_len);
  pbl_test_assert_eq(MicClientAppStream, mic_manager_get_owner());
  pbl_test_assert_eq(1, s_notify_count);
  pbl_test_assert_eq(mic_stream_event_type(s_last_datum), MicStreamEventStarted);
  pbl_test_assert_eq(mic_stream_event_stream_id(s_last_datum), s_stream_id);

  prv_deliver_chunk(42);
  prv_deliver_chunk(43);
  pbl_test_assert_eq(2, s_encode_count);
  pbl_test_assert_eq(2, s_frames_sent);
  pbl_test_assert_eq(43, s_last_frame_byte);

  // A duplicate setup answer is ignored
  mic_stream_service_handle_setup_result(s_transfer_session, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(1, s_notify_count);

  // Only the owner can stop it
  mic_stream_service_stop(PebbleTask_Worker);
  pbl_test_assert(mic_stream_service_is_active());

  // App stops: transfer is ended politely, no event
  mic_stream_service_stop(PebbleTask_App);
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
  pbl_test_assert_eq(1, s_transfer_stopped_count);
  pbl_test_assert_eq(0, s_transfer_cancelled_count);
  pbl_test_assert_eq(1, s_notify_count);
}

PBL_TEST(mic_stream, refused_by_phone) {
  prv_start_ok();
  mic_stream_service_handle_setup_result(s_transfer_session, VoiceEndpointResultFailDisabled);
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  pbl_test_assert_eq(1, s_transfer_cancelled_count);
  pbl_test_assert(!mic_manager_is_busy());
  prv_assert_stopped_event(MicStreamServiceStopReasonPhone);
}

PBL_TEST(mic_stream, setup_timeout) {
  prv_start_ok();
  struct pbl_delayed_work *timer = fake_work_get_next();
  pbl_test_assert(timer != nullptr);
  fake_work_fire(timer);
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert_eq(1, s_transfer_cancelled_count);
  prv_assert_stopped_event(MicStreamServiceStopReasonPhone);
}

PBL_TEST(mic_stream, stopped_by_phone) {
  prv_start_and_accept();
  s_transfer_stop_cb(s_transfer_session);
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  // The endpoint already tore its side down; we must not send a stop back
  pbl_test_assert_eq(0, s_transfer_stopped_count);
  pbl_test_assert_eq(0, s_transfer_cancelled_count);
  prv_assert_stopped_event(MicStreamServiceStopReasonPhone);
}

PBL_TEST(mic_stream, focus_lost) {
  // Idle: nothing happens
  mic_stream_service_handle_app_focus_lost();
  pbl_test_assert_eq(0, s_notify_count);

  prv_start_and_accept();
  mic_stream_service_handle_app_focus_lost();
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
  pbl_test_assert_eq(1, s_transfer_stopped_count);
  prv_assert_stopped_event(MicStreamServiceStopReasonFocusLost);
}

PBL_TEST(mic_stream, focus_lost_during_setup) {
  prv_start_ok();
  mic_stream_service_handle_app_focus_lost();
  pbl_test_assert(!mic_stream_service_is_active());
  prv_assert_stopped_event(MicStreamServiceStopReasonFocusLost);
  // A late answer from the phone does not start the mic
  mic_stream_service_handle_setup_result(s_transfer_session, VoiceEndpointResultSuccess);
  pbl_test_assert(!s_mic_running);
}

PBL_TEST(mic_stream, preempted_by_dictation) {
  prv_start_and_accept();

  // voice_start_dictation() stops the stream before it takes the mic
  mic_stream_service_handle_system_preempt();
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  pbl_test_assert_eq(1, s_transfer_stopped_count);
  prv_assert_stopped_event(MicStreamServiceStopReasonPreempted);
  pbl_test_assert(prv_start_dictation());
}

PBL_TEST(mic_stream, preempted_through_mic_manager) {
  prv_start_and_accept();
  pbl_test_assert(prv_start_dictation());
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  pbl_test_assert(s_mic_buffer == s_dictation_buffer);
  prv_assert_stopped_event(MicStreamServiceStopReasonPreempted);
}

PBL_TEST(mic_stream, stop_on_app_exit) {
  prv_start_and_accept();
  const uint32_t events = s_notify_count;

  mic_stream_service_stop(PebbleTask_Worker);
  pbl_test_assert(mic_stream_service_is_active());

  mic_stream_service_stop(PebbleTask_App);
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  pbl_test_assert_eq(events, s_notify_count);

  // Can start again afterwards, with a new id
  const uint32_t first_id = s_stream_id;
  pbl_test_assert_eq(MicStreamServiceStartOk,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  pbl_test_assert_eq(2, s_setup_sessions);
  pbl_test_assert(s_stream_id != first_id);
}

PBL_TEST(mic_stream, refused_while_capturing) {
  pbl_test_assert(mic_manager_reserve(MicClientAppCapture));
  pbl_test_assert_eq(MicStreamServiceStartErrBusy,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert_eq(0, s_setup_sessions);
  mic_manager_release(MicClientAppCapture);
}

PBL_TEST(mic_stream, endpoint_busy) {
  // Dictation holds the audio endpoint before it starts the mic
  s_transfer_busy = true;
  pbl_test_assert_eq(MicStreamServiceStartErrBusy,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!mic_manager_is_busy());
  pbl_test_assert_eq(0, s_setup_sessions);
  // Nothing to tear down later
  mic_stream_service_handle_system_preempt();
  pbl_test_assert_eq(0, s_transfer_stopped_count);
  pbl_test_assert_eq(0, s_transfer_cancelled_count);
  pbl_test_assert_eq(0, s_notify_count);
}

PBL_TEST(mic_stream, system_app_has_no_uuid) {
  s_md.is_unprivileged = false;
  prv_start_ok();
  pbl_test_assert(!s_setup_had_uuid);
}

PBL_TEST(mic_stream, setup_result_for_another_session_is_ignored) {
  // A late answer for an earlier, torn down stream must not start this one
  prv_start_ok();
  mic_stream_service_handle_setup_result(s_transfer_session - 1, VoiceEndpointResultSuccess);
  pbl_test_assert(!s_mic_running);
  pbl_test_assert(mic_stream_service_is_active());
  pbl_test_assert_eq(0, s_notify_count);
  mic_stream_service_handle_setup_result(s_transfer_session, VoiceEndpointResultSuccess);
  pbl_test_assert(s_mic_running);
}

PBL_TEST(mic_stream, phone_disconnect) {
  prv_start_and_accept();
  // Another app's session closing doesn't matter
  mic_stream_service_handle_comm_session_event(
      &(PebbleCommSessionEvent){.is_open = false, .is_system = false});
  pbl_test_assert(mic_stream_service_is_active());
  mic_stream_service_handle_comm_session_event(
      &(PebbleCommSessionEvent){.is_open = false, .is_system = true});
  pbl_test_assert(!mic_stream_service_is_active());
  pbl_test_assert(!s_mic_running);
  // Nothing to send to a phone that's gone
  pbl_test_assert_eq(0, s_transfer_stopped_count);
  pbl_test_assert_eq(1, s_transfer_cancelled_count);
  prv_assert_stopped_event(MicStreamServiceStopReasonPhone);
}

PBL_TEST(mic_stream, dictation_session_holds_off_apps) {
  mic_manager_set_dictation_active(true);
  pbl_test_assert_eq(MicStreamServiceStartErrBusy,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  pbl_test_assert_eq(0, s_setup_sessions);
  mic_manager_set_dictation_active(false);
  prv_start_ok();
}

PBL_TEST(mic_stream, no_phone) {
  s_no_phone = true;
  pbl_test_assert_eq(MicStreamServiceStartErrUnavailable,
                     mic_stream_service_start(PebbleTask_App, &s_stream_id));
  pbl_test_assert(!mic_manager_is_busy());
  pbl_test_assert_eq(0, s_setup_sessions);
}
