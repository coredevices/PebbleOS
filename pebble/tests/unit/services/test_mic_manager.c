/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl_test.h>
#include <pebble/services/mic_manager.h>
#include <services/mic_manager/mic_source.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_mutex.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <stubs_logging.h>

// Fake mic source
////////////////////////////////////////////////////////////////

static bool s_mic_running;
static int s_start_count;
static int s_stop_count;
static MicDataHandlerCB s_handler;
static int16_t *s_buffer;

bool mic_source_start(MicDataHandlerCB data_handler, void *context, int16_t *audio_buffer,
                      size_t audio_buffer_len) {
  if (s_mic_running) {
    return false;
  }
  s_mic_running = true;
  s_start_count++;
  s_handler = data_handler;
  s_buffer = audio_buffer;
  return true;
}

static int s_drain_count;

bool mic_source_drain(void) {
  pbl_test_assert(s_mic_running);
  // One more batch after the first
  return ++s_drain_count == 1;
}

void mic_source_stop(void) {
  s_mic_running = false;
  s_stop_count++;
  s_handler = nullptr;
  s_buffer = nullptr;
}

// Fake banner
////////////////////////////////////////////////////////////////

static bool s_banner_visible;

void mic_banner_show(void) {
  s_banner_visible = true;
}

void mic_banner_hide(void) {
  s_banner_visible = false;
}

// Clients
////////////////////////////////////////////////////////////////

static int16_t s_dictation_buffer[320];
static int16_t s_app_buffer[160];

static void prv_dictation_handler(int16_t *samples, size_t sample_count, void *context) {
}

static void prv_app_handler(int16_t *samples, size_t sample_count, void *context) {
}

static int s_preempted_count;
static MicClient s_owner_seen_in_preempt;
static bool s_reacquire_in_preempt;
static bool s_reacquire_result;

static void prv_app_preempted(void *context) {
  s_preempted_count++;
  s_owner_seen_in_preempt = mic_manager_get_owner();
  // A client that misbehaves and releases anyway must not affect the new owner
  mic_manager_release(MicClientAppStream);
  if (s_reacquire_in_preempt) {
    s_reacquire_result = mic_manager_acquire(MicClientAppStream, prv_app_handler, nullptr,
                                             s_app_buffer, 160, prv_app_preempted, nullptr);
  }
}

static bool prv_acquire_app(void) {
  return mic_manager_acquire(MicClientAppStream, prv_app_handler, nullptr, s_app_buffer, 160,
                             prv_app_preempted, nullptr);
}

static bool prv_acquire_dictation(void) {
  return mic_manager_acquire(MicClientVoiceDictation, prv_dictation_handler, nullptr,
                             s_dictation_buffer, 320, nullptr, nullptr);
}

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(mic_manager) {
  fake_mutex_reset(false);
  s_mic_running = false;
  s_start_count = 0;
  s_stop_count = 0;
  s_drain_count = 0;
  s_handler = nullptr;
  s_buffer = nullptr;
  s_preempted_count = 0;
  s_owner_seen_in_preempt = MicClientNone;
  s_reacquire_in_preempt = false;
  s_reacquire_result = true;
  s_banner_visible = false;
  mic_manager_init();
}

PBL_TEST_TEARDOWN(mic_manager) {
  fake_mutex_assert_all_unlocked();
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(mic_manager, acquire_release) {
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());

  pbl_test_assert(prv_acquire_app());
  pbl_test_assert_eq(MicClientAppStream, mic_manager_get_owner());
  pbl_test_assert_eq(1, s_start_count);
  pbl_test_assert(s_handler == prv_app_handler);
  pbl_test_assert(s_buffer == s_app_buffer);

  // Same client twice is refused
  pbl_test_assert(!prv_acquire_app());
  pbl_test_assert_eq(1, s_start_count);

  mic_manager_release(MicClientAppStream);
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
  pbl_test_assert_eq(1, s_stop_count);
  pbl_test_assert(!s_mic_running);

  // Release when not owning is a no-op
  mic_manager_release(MicClientAppStream);
  mic_manager_release(MicClientNone);
  pbl_test_assert_eq(1, s_stop_count);
}

PBL_TEST(mic_manager, only_the_owner_drains) {
  pbl_test_assert(!mic_manager_drain(MicClientNone));
  pbl_test_assert(!mic_manager_drain(MicClientVoiceDictation));
  pbl_test_assert(prv_acquire_dictation());
  pbl_test_assert(!mic_manager_drain(MicClientAppStream));
  pbl_test_assert_eq(0, s_drain_count);

  pbl_test_assert(mic_manager_drain(MicClientVoiceDictation));
  pbl_test_assert(!mic_manager_drain(MicClientVoiceDictation));
  pbl_test_assert_eq(2, s_drain_count);

  // It keeps the mic until it releases it
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  mic_manager_release(MicClientVoiceDictation);
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
}

PBL_TEST(mic_manager, invalid_args) {
  pbl_test_assert(!mic_manager_acquire(MicClientNone, prv_app_handler, nullptr, s_app_buffer, 160,
                                       nullptr, nullptr));
  pbl_test_assert(!mic_manager_acquire(MicClientAppStream, nullptr, nullptr, s_app_buffer, 160,
                                       nullptr, nullptr));
  pbl_test_assert(!mic_manager_acquire(MicClientAppStream, prv_app_handler, nullptr, nullptr, 160,
                                       nullptr, nullptr));
  pbl_test_assert(!mic_manager_acquire(MicClientAppStream, prv_app_handler, nullptr, s_app_buffer,
                                       0, nullptr, nullptr));
  pbl_test_assert_eq(0, s_start_count);
}

PBL_TEST(mic_manager, app_refused_while_dictation_owns) {
  pbl_test_assert(prv_acquire_dictation());
  pbl_test_assert(!prv_acquire_app());
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  pbl_test_assert_eq(1, s_start_count);

  // App release while dictation owns changes nothing
  mic_manager_release(MicClientAppStream);
  pbl_test_assert(s_mic_running);
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());

  mic_manager_release(MicClientVoiceDictation);
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
}

PBL_TEST(mic_manager, dictation_preempts_app) {
  pbl_test_assert(prv_acquire_app());

  pbl_test_assert(prv_acquire_dictation());
  pbl_test_assert_eq(1, s_preempted_count);
  // The app was already released when told, so its own release was a no-op
  pbl_test_assert_eq(MicClientNone, s_owner_seen_in_preempt);
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  pbl_test_assert_eq(2, s_start_count);
  pbl_test_assert_eq(1, s_stop_count);
  pbl_test_assert(s_handler == prv_dictation_handler);
  pbl_test_assert(s_buffer == s_dictation_buffer);

  mic_manager_release(MicClientVoiceDictation);
  pbl_test_assert(!s_mic_running);
}

PBL_TEST(mic_manager, app_cannot_reacquire_during_preempt) {
  pbl_test_assert(prv_acquire_app());
  s_reacquire_in_preempt = true;

  pbl_test_assert(prv_acquire_dictation());
  pbl_test_assert_eq(1, s_preempted_count);
  pbl_test_assert(!s_reacquire_result);
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  pbl_test_assert(s_handler == prv_dictation_handler);
}

PBL_TEST(mic_manager, driver_start_failure) {
  // Simulate the driver being busy outside our control
  s_mic_running = true;
  pbl_test_assert(!prv_acquire_app());
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
}

PBL_TEST(mic_manager, reservation) {
  pbl_test_assert(mic_manager_reserve(MicClientAppStream));
  pbl_test_assert(mic_manager_is_busy());
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
  pbl_test_assert(!mic_manager_reserve(MicClientAppStream));
  // Only an app may reserve
  pbl_test_assert(!mic_manager_reserve(MicClientVoiceDictation));

  // The reserving client acquires, which consumes the reservation
  pbl_test_assert(prv_acquire_app());
  pbl_test_assert(!mic_manager_reserve(MicClientAppStream));
  mic_manager_release(MicClientAppStream);
  pbl_test_assert(!mic_manager_is_busy());

  // Release drops a reservation that never acquired
  pbl_test_assert(mic_manager_reserve(MicClientAppStream));
  mic_manager_release(MicClientAppStream);
  pbl_test_assert(!mic_manager_is_busy());
  // Only the acquired session ran the mic
  pbl_test_assert_eq(1, s_stop_count);
}

PBL_TEST(mic_manager, dictation_ignores_reservation) {
  pbl_test_assert(mic_manager_reserve(MicClientAppStream));
  pbl_test_assert(prv_acquire_dictation());
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  // The app's later acquire fails rather than preempting
  pbl_test_assert(!prv_acquire_app());
  mic_manager_release(MicClientAppStream);
  mic_manager_release(MicClientVoiceDictation);
  pbl_test_assert(!mic_manager_is_busy());
}

PBL_TEST(mic_manager, banner_follows_app_ownership) {
  // A pending reservation doesn't run the mic, so no banner
  pbl_test_assert(mic_manager_reserve(MicClientAppStream));
  pbl_test_assert(!s_banner_visible);
  pbl_test_assert(prv_acquire_app());
  pbl_test_assert(s_banner_visible);
  mic_manager_release(MicClientAppStream);
  pbl_test_assert(!s_banner_visible);

  // Dictation has its own UI
  pbl_test_assert(prv_acquire_app());
  pbl_test_assert(prv_acquire_dictation());
  pbl_test_assert(!s_banner_visible);
  mic_manager_release(MicClientVoiceDictation);
  pbl_test_assert(!s_banner_visible);
}

PBL_TEST(mic_manager, dictation_session_holds_off_apps) {
  mic_manager_set_dictation_active(true);
  pbl_test_assert(mic_manager_is_busy());
  pbl_test_assert(!mic_manager_reserve(MicClientAppStream));
  pbl_test_assert(!prv_acquire_app());
  // Dictation itself still acquires once the phone answers
  pbl_test_assert(prv_acquire_dictation());
  mic_manager_release(MicClientVoiceDictation);
  mic_manager_set_dictation_active(false);
  pbl_test_assert(!mic_manager_is_busy());
  pbl_test_assert(prv_acquire_app());
  mic_manager_release(MicClientAppStream);
}
