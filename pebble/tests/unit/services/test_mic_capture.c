/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/wire/wire.h>

#include <fake_mutex.h>
#include <fake_pbl_malloc.h>
#include <fake_settings.h>
#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_install_manager_private.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/mic_capture.h>
#include <pebble/services/mic_manager.h>
#include <pebble/ui/modals/modal_manager.h>
#include <services/mic_manager/mic_source.h>
#include <stubs_logging.h>

static const Uuid s_app = {.byte0 = 1};
static const Uuid s_other = {.byte0 = 2};
static PebbleProcessMd s_md;
static bool s_have_md;
static bool s_watchface;
static bool s_modal;
static bool s_running;
static bool s_driver_fails;
static unsigned s_starts;
static MicDataHandlerCB s_handler;
static void *s_context;
static int16_t *s_buffer;
static size_t s_buffer_len;
static unsigned s_notify_count;
static void *s_last_datum;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &mic_capture_chan) {
    s_notify_count++;
    s_last_datum = data;
  }
}

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return s_have_md ? &s_md : nullptr;
}

bool app_manager_is_watchface_running(void) {
  return s_watchface;
}
bool modal_manager_get_enabled(void) {
  return true;
}
ModalProperty modal_manager_get_properties(void) {
  return s_modal ? ModalProperty_Exists : ModalPropertyDefault;
}

int pbl_fs_unlink(const char *path) {
  fake_settings_reset();
  return 0;
}

bool mic_source_start(MicDataHandlerCB handler, void *context, int16_t *buffer, size_t len) {
  if (s_running || s_driver_fails)
    return false;
  s_running = true;
  s_starts++;
  s_handler = handler;
  s_context = context;
  s_buffer = buffer;
  s_buffer_len = len;
  return true;
}

void mic_source_stop(void) {
  s_running = false;
  s_handler = nullptr;
}

static int32_t s_gain;

bool mic_source_set_gain(int32_t gain_mdb) {
  pbl_test_assert(s_running);
  s_gain = gain_mdb;
  return true;
}

static void prv_deliver(int16_t value) {
  pbl_test_assert(s_running);
  for (size_t i = 0; i < s_buffer_len; i++)
    s_buffer[i] = value;
  s_handler(s_buffer, s_buffer_len, s_context);
}

static unsigned s_install_callbacks;
void app_install_clear_app_db(void) {
}
bool app_fetch_in_progress(void) {
  return false;
}
void app_fetch_cancel_from_sys_work(void) {
}
bool app_install_do_callbacks(InstallEventType type, AppInstallId id, Uuid *uuid,
                              InstallCallbackDoneCallback cb, void *data) {
  s_install_callbacks++;
  pbl_free(uuid);
  return true;
}

static void prv_snapshot(const Uuid *first, const Uuid *second) {
  const Uuid *apps[] = {&s_app, &s_other};
  for (unsigned i = 0; i < 2; i++) {
    AppDBEntry entry = {.uuid = *apps[i]};
    if ((first && uuid_equal(first, apps[i])) || (second && uuid_equal(second, apps[i]))) {
      entry.permissions = APP_DB_PERMISSION_MICROPHONE;
    }
    pbl_test_assert_eq(
        0, app_db_insert((uint8_t *)apps[i], UUID_SIZE, (uint8_t *)&entry, sizeof(entry)));
  }
}

static uint32_t prv_start(void) {
  prv_snapshot(&s_app, nullptr);
  const int32_t session = mic_capture_service_start(PebbleTask_App);
  pbl_test_assert(session > 0);
  pbl_test_assert(s_running);
  pbl_test_assert_eq(320, s_buffer_len);
  // The driver writes into kernel heap that only lives as long as the capture
  pbl_test_assert(fake_pbl_malloc_contains(s_buffer));
  return (uint32_t)session;
}

static void prv_stopped(uint32_t session, MicCaptureStopReason reason) {
  pbl_test_assert(!s_running);
  pbl_test_assert_eq(MicCaptureEventStopped, mic_capture_event_type(s_last_datum));
  pbl_test_assert_eq(reason, mic_capture_event_stop_reason(s_last_datum));
  pbl_test_assert_eq(session, mic_capture_event_session(s_last_datum));
  int16_t samples[320];
  pbl_test_assert_eq(0, mic_capture_service_read(PebbleTask_App, session, samples));
}

PBL_TEST_SETUP(mic_capture) {
  s_notify_count = 0;
  s_last_datum = nullptr;
  fake_mutex_reset(false);
  fake_settings_reset();
  fake_pbl_malloc_clear_tracking();
  s_md = (PebbleProcessMd){.uuid = s_app, .is_unprivileged = true};
  s_have_md = true;
  s_watchface = false;
  s_modal = false;
  s_running = false;
  s_driver_fails = false;
  s_starts = 0;
  s_gain = 0;
  app_db_init();
  s_install_callbacks = 0;
  mic_manager_init();
  mic_capture_service_init();
}

PBL_TEST_TEARDOWN(mic_capture) {
  mic_capture_service_stop_for_task(PebbleTask_App);
  mic_manager_release(MicClientVoiceDictation);
  fake_settings_reset();
  fake_mutex_assert_all_unlocked();
  fake_pbl_malloc_check_net_allocs();
}

PBL_TEST(mic_capture, permission_required_and_grants_are_app_specific) {
  pbl_test_assert_eq(-MicCaptureStartErrPermissionDenied,
                     mic_capture_service_start(PebbleTask_App));
  prv_snapshot(&s_other, nullptr);
  pbl_test_assert_eq(-MicCaptureStartErrPermissionDenied,
                     mic_capture_service_start(PebbleTask_App));
  pbl_test_assert_eq(0, s_starts);
  const uint32_t session = prv_start();
  mic_capture_service_stop(PebbleTask_App, session);
  app_db_init();
  pbl_test_assert(app_db_microphone_granted(&s_app));
  pbl_test_assert(mic_capture_service_start(PebbleTask_App) > 0);
}

PBL_TEST(mic_capture, raw_pcm_queue_is_bounded_and_preserves_signed_samples) {
  const uint32_t session = prv_start();
  prv_deliver(-1234);
  prv_deliver(2345);
  prv_deliver(32767);
  pbl_test_assert_eq(1, s_notify_count);
  int16_t samples[320];
  pbl_test_assert_eq(320, mic_capture_service_read(PebbleTask_App, session, samples));
  for (int i = 0; i < 320; i++)
    pbl_test_assert_eq(-1234, samples[i]);
  pbl_test_assert_eq(2, s_notify_count);
  pbl_test_assert_eq(320, mic_capture_service_read(PebbleTask_App, session, samples));
  pbl_test_assert_eq(2345, samples[319]);
  pbl_test_assert_eq(0, mic_capture_service_read(PebbleTask_App, session, samples));
  prv_deliver(-42);
  pbl_test_assert_eq(320, mic_capture_service_read(PebbleTask_App, session, samples));
  pbl_test_assert_eq(-42, samples[0]);
}

PBL_TEST(mic_capture, revocation_drops_queued_audio) {
  const uint32_t session = prv_start();
  prv_deliver(99);
  prv_snapshot(&s_other, nullptr);
  prv_stopped(session, MicCaptureStopReasonPermissionRevoked);
  pbl_test_assert_eq(-MicCaptureStartErrPermissionDenied,
                     mic_capture_service_start(PebbleTask_App));
}

PBL_TEST(mic_capture, empty_snapshot_and_clear_revoke_capture) {
  uint32_t session = prv_start();
  prv_snapshot(nullptr, nullptr);
  prv_stopped(session, MicCaptureStopReasonPermissionRevoked);
  session = prv_start();
  pbl_test_assert_eq(0, app_db_flush());
  prv_stopped(session, MicCaptureStopReasonPermissionRevoked);
}

PBL_TEST(mic_capture, snapshot_update_preserves_a_retained_grant) {
  const uint32_t session = prv_start();
  prv_snapshot(&s_other, &s_app);
  pbl_test_assert(mic_capture_service_is_active(PebbleTask_App, session));
  pbl_test_assert_eq(0, s_notify_count);
}

PBL_TEST(mic_capture, focus_loss_and_exit_stop_capture) {
  const uint32_t session = prv_start();
  mic_capture_service_handle_focus_lost();
  prv_stopped(session, MicCaptureStopReasonFocusLost);
  const uint32_t next = prv_start();
  pbl_test_assert(next != session);
  s_have_md = false;
  const int event_count = s_notify_count;
  mic_capture_service_stop_for_task(PebbleTask_App);
  pbl_test_assert(!s_running);
  pbl_test_assert_eq(event_count, s_notify_count);
}

static void prv_dictation(int16_t *samples, size_t count, void *context) {
}

PBL_TEST(mic_capture, dictation_preempts_capture) {
  const uint32_t session = prv_start();
  int16_t buffer[320];
  pbl_test_assert(mic_manager_acquire(MicClientVoiceDictation, prv_dictation, nullptr, buffer, 320,
                                      nullptr, nullptr));
  pbl_test_assert_eq(MicClientVoiceDictation, mic_manager_get_owner());
  pbl_test_assert_eq(session, mic_capture_event_session(s_last_datum));
  pbl_test_assert_eq(MicCaptureStopReasonInterrupted, mic_capture_event_stop_reason(s_last_datum));
  mic_capture_service_stop(PebbleTask_App, session);
  pbl_test_assert(s_running);
  pbl_test_assert_eq(-MicCaptureStartErrBusy, mic_capture_service_start(PebbleTask_App));
}

PBL_TEST(mic_capture, workers_watchfaces_and_obscured_apps_are_refused) {
  pbl_test_assert_eq(-MicCaptureStartErrNotForeground,
                     mic_capture_service_start(PebbleTask_Worker));
  s_watchface = true;
  pbl_test_assert_eq(-MicCaptureStartErrWatchface, mic_capture_service_start(PebbleTask_App));
  s_watchface = false;
  s_modal = true;
  pbl_test_assert_eq(-MicCaptureStartErrNotForeground, mic_capture_service_start(PebbleTask_App));
  s_modal = false;
  s_have_md = false;
  pbl_test_assert_eq(-MicCaptureStartErrNotForeground, mic_capture_service_start(PebbleTask_App));
  pbl_test_assert_eq(0, s_starts);
}

PBL_TEST(mic_capture, a_stale_session_or_another_app_cannot_read_or_stop) {
  const uint32_t old = prv_start();
  mic_capture_service_stop(PebbleTask_App, old);
  const uint32_t session = prv_start();
  prv_deliver(7);
  int16_t samples[320];
  pbl_test_assert_eq(0, mic_capture_service_read(PebbleTask_App, old, samples));
  mic_capture_service_stop(PebbleTask_App, old);
  pbl_test_assert(s_running);
  pbl_test_assert_eq(0, mic_capture_service_read(PebbleTask_Worker, session, samples));
  s_md.uuid = s_other;
  pbl_test_assert_eq(0, mic_capture_service_read(PebbleTask_App, session, samples));
  mic_capture_service_stop(PebbleTask_App, session);
  pbl_test_assert(s_running);
  s_md.uuid = s_app;
  pbl_test_assert_eq(320, mic_capture_service_read(PebbleTask_App, session, samples));
}

static void prv_insert(const Uuid *uuid, uint32_t permissions, size_t len) {
  AppDBEntry entry = {.uuid = *uuid, .permissions = permissions};
  pbl_test_assert_eq(0, app_db_insert((uint8_t *)uuid, UUID_SIZE, (uint8_t *)&entry, len));
}

PBL_TEST(mic_capture, legacy_and_permission_only_metadata_updates) {
  uint32_t session = prv_start();
  unsigned callbacks = s_install_callbacks;
  // Granting another app only changes its permissions
  prv_insert(&s_other, APP_DB_PERMISSION_MICROPHONE, sizeof(AppDBEntry));
  pbl_test_assert_eq(callbacks, s_install_callbacks);
  pbl_test_assert(mic_capture_service_is_active(PebbleTask_App, session));
  // Revoking another app leaves the capture alone
  prv_insert(&s_other, 0, sizeof(AppDBEntry));
  pbl_test_assert(mic_capture_service_is_active(PebbleTask_App, session));
  pbl_test_assert(!app_db_microphone_granted(&s_other));
  // Identical metadata may be a rebuilt binary, so it reinstalls
  prv_insert(&s_app, APP_DB_PERMISSION_MICROPHONE, sizeof(AppDBEntry));
  pbl_test_assert_eq(++callbacks, s_install_callbacks);
  pbl_test_assert(mic_capture_service_is_active(PebbleTask_App, session));
  // Legacy metadata, e.g. from an older companion, reinstalls but leaves the grant alone
  prv_insert(&s_app, 0, APP_DB_LEGACY_ENTRY_SIZE);
  pbl_test_assert_eq(++callbacks, s_install_callbacks);
  pbl_test_assert(mic_capture_service_is_active(PebbleTask_App, session));
  pbl_test_assert(app_db_microphone_granted(&s_app));
  // Only the extended form revokes
  prv_insert(&s_app, 0, sizeof(AppDBEntry));
  prv_stopped(session, MicCaptureStopReasonPermissionRevoked);
  pbl_test_assert(!app_db_microphone_granted(&s_app));
}

PBL_TEST(mic_capture, data_is_published_again_while_the_app_stays_behind) {
  const uint32_t session = prv_start();
  prv_deliver(1);
  prv_deliver(2);
  pbl_test_assert_eq(1, s_notify_count);
  pbl_test_assert_eq(MicCaptureEventData, mic_capture_event_type(s_last_datum));
  pbl_test_assert_eq(session, mic_capture_event_session(s_last_datum));
  // As if that notification was lost: the queue is full and frames are dropped
  for (int i = 0; i < 24; i++)
    prv_deliver(3);
  pbl_test_assert_eq(1, s_notify_count);
  prv_deliver(3);
  pbl_test_assert_eq(2, s_notify_count);
  pbl_test_assert_eq(MicCaptureEventData, mic_capture_event_type(s_last_datum));
  int16_t samples[320];
  pbl_test_assert_eq(320, mic_capture_service_read(PebbleTask_App, session, samples));
  pbl_test_assert_eq(1, samples[0]);
}

PBL_TEST(mic_capture, records_keep_the_legacy_size) {
  prv_insert(&s_app, APP_DB_PERMISSION_MICROPHONE, sizeof(AppDBEntry));
  // Older firmware copies the stored length into its smaller AppDBEntry
  pbl_test_assert_eq(APP_DB_LEGACY_ENTRY_SIZE, app_db_get_len((uint8_t *)&s_app, UUID_SIZE));
  AppDBEntry entry;
  pbl_test_assert_eq(0,
                     app_db_read((uint8_t *)&s_app, UUID_SIZE, (uint8_t *)&entry, sizeof(entry)));
  pbl_test_assert_eq(APP_DB_PERMISSION_MICROPHONE, entry.permissions);
  // Deleting the app drops the grant with it
  pbl_test_assert_eq(0, app_db_delete((uint8_t *)&s_app, UUID_SIZE));
  prv_insert(&s_app, 0, APP_DB_LEGACY_ENTRY_SIZE);
  pbl_test_assert(!app_db_microphone_granted(&s_app));
}

PBL_TEST(mic_capture, refused_while_streaming) {
  prv_snapshot(&s_app, nullptr);
  // Includes a stream still waiting for the phone, which doesn't hold the mic yet
  pbl_test_assert(mic_manager_reserve(MicClientAppStream));
  pbl_test_assert_eq(-MicCaptureStartErrBusy, mic_capture_service_start(PebbleTask_App));
  pbl_test_assert(!s_running);
  mic_manager_release(MicClientAppStream);
  const int32_t session = mic_capture_service_start(PebbleTask_App);
  pbl_test_assert(session > 0);
  pbl_test_assert_eq(MicClientAppCapture, mic_manager_get_owner());
  // A stream can't reserve the mic under the capture
  pbl_test_assert(!mic_manager_reserve(MicClientAppStream));
  mic_capture_service_stop(PebbleTask_App, (uint32_t)session);
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
}

PBL_TEST(mic_capture, gain_is_only_set_by_the_running_capture) {
  pbl_test_assert(!mic_capture_service_set_gain(PebbleTask_App, 0, 42000));
  const uint32_t old = prv_start();
  pbl_test_assert(mic_capture_service_set_gain(PebbleTask_App, old, 42000));
  pbl_test_assert_eq(42000, s_gain);
  mic_capture_service_stop(PebbleTask_App, old);
  pbl_test_assert(!mic_capture_service_set_gain(PebbleTask_App, old, 1000));

  const uint32_t session = prv_start();
  pbl_test_assert(!mic_capture_service_set_gain(PebbleTask_App, old, 1000));
  pbl_test_assert(!mic_capture_service_set_gain(PebbleTask_Worker, session, 1000));

  // Nor once dictation has taken the mic
  int16_t buffer[320];
  pbl_test_assert(mic_manager_acquire(MicClientVoiceDictation, prv_dictation, nullptr, buffer, 320,
                                      nullptr, nullptr));
  pbl_test_assert(!mic_capture_service_set_gain(PebbleTask_App, session, 1000));
  pbl_test_assert_eq(42000, s_gain);
}

PBL_TEST(mic_capture, malformed_metadata_does_not_grant_permission) {
  AppDBEntry entry = {.uuid = s_app, .permissions = APP_DB_PERMISSION_MICROPHONE};
  pbl_test_assert_eq(
      -EINVAL, app_db_insert((uint8_t *)&s_other, UUID_SIZE, (uint8_t *)&entry, sizeof(entry)));
  pbl_test_assert_eq(
      -EINVAL, app_db_insert((uint8_t *)&s_app, UUID_SIZE, (uint8_t *)&entry, sizeof(entry) - 1));
  pbl_test_assert(!app_db_microphone_granted(&s_app));
}

PBL_TEST(mic_capture, removing_app_metadata_revokes_capture) {
  uint32_t session = prv_start();
  pbl_test_assert_eq(0, app_db_delete((uint8_t *)&s_app, UUID_SIZE));
  prv_stopped(session, MicCaptureStopReasonPermissionRevoked);
}

PBL_TEST(mic_capture, driver_failure_leaves_no_active_capture) {
  prv_snapshot(&s_app, nullptr);
  s_driver_fails = true;
  pbl_test_assert_eq(-MicCaptureStartErrUnavailable, mic_capture_service_start(PebbleTask_App));
  pbl_test_assert_eq(MicClientNone, mic_manager_get_owner());
  pbl_test_assert(!s_running);
}
