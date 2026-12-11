/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/sem.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/apps/core/progress_ui.h>
#include <pebble/core/events.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/firmware_update.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/services/runlevel.h>

FAKE_VALUE_FUNC(int, pbl_sem_take, struct pbl_sem *, pbl_timeout_t);
FAKE_VOID_FUNC(pbl_sem_give, struct pbl_sem *);
FAKE_VALUE_FUNC(bool, battery_monitor_critical_lockout);
FAKE_VOID_FUNC(services_set_runlevel, RunLevel);
FAKE_VOID_FUNC(modal_manager_pop_all);
FAKE_VALUE_FUNC(bool, app_manager_launch_new_app, const AppLaunchConfig *);
FAKE_VALUE_FUNC(const PebbleProcessMd *, progress_ui_app_get_info);
FAKE_VOID_FUNC(put_bytes_expect_init, uint32_t);
FAKE_VOID_FUNC(system_message_send_firmware_start_response, FirmwareUpdateStatus);

#define FAKES(FAKE)                      \
  FAKE(pbl_sem_take)                     \
  FAKE(pbl_sem_give)                     \
  FAKE(battery_monitor_critical_lockout) \
  FAKE(services_set_runlevel)            \
  FAKE(modal_manager_pop_all)            \
  FAKE(app_manager_launch_new_app)       \
  FAKE(progress_ui_app_get_info)         \
  FAKE(put_bytes_expect_init)            \
  FAKE(system_message_send_firmware_start_response)

static const PebbleProcessMd s_progress_md;

static void prv_system_message(PebbleSystemMessageEventType type, uint32_t transferred,
                               uint32_t total) {
  PebbleSystemMessageEvent event = {
    .type = type,
    .bytes_transferred = transferred,
    .total_transfer_size = total,
  };
  firmware_update_event_handler(&event);
}

static void prv_put_bytes(PebblePutBytesEventType type, PutBytesObjectType object, uint8_t percent,
                          uint32_t bytes, bool failed) {
  PebblePutBytesEvent event = {
    .type = type,
    .progress_percent = percent,
    .object_type = object,
    .failed = failed,
    .bytes_transferred = bytes,
  };
  firmware_update_pb_event_handler(&event);
}

PBL_TEST_SETUP(firmware_update) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  progress_ui_app_get_info_fake.return_val = &s_progress_md;
  firmware_update_init();
}

PBL_TEST_TEARDOWN(firmware_update) {
  pbl_sem_take_fake.return_val = 0;
  prv_system_message(PebbleSystemMessageFirmwareUpdateComplete, 0, 0);
}

PBL_TEST(firmware_update, start) {
  pbl_test_assert(!firmware_update_is_in_progress());
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);

  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 1000);

  pbl_test_assert(firmware_update_is_in_progress());
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateRunning);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_FirmwareUpdate);
  pbl_test_assert_eq(modal_manager_pop_all_fake.call_count, 1);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 1);
  pbl_test_assert_eq(put_bytes_expect_init_fake.call_count, 1);
  pbl_test_assert_eq(put_bytes_expect_init_fake.arg0_val, 40000);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateRunning);
  pbl_test_assert_eq(pbl_sem_give_fake.call_count, 1);

  // A second start while running only replies
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 1000);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 1);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.call_count, 2);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateRunning);
}

PBL_TEST(firmware_update, start_on_critical_battery) {
  battery_monitor_critical_lockout_fake.return_val = true;
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 1000);
  pbl_test_assert(!firmware_update_is_in_progress());
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateCancelled);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateCancelled);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 0);
}

PBL_TEST(firmware_update, start_while_busy) {
  pbl_sem_take_fake.return_val = -EBUSY;
  prv_system_message(PebbleSystemMessageFirmwareUpdateStartLegacy, 0, 0);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateStopped);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 0);
  pbl_test_assert_eq(pbl_sem_give_fake.call_count, 0);
}

PBL_TEST(firmware_update, progress_in_bytes) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 100, 1000);
  // Resumed
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 10);

  prv_put_bytes(PebblePutBytesEventTypeStart, ObjectFirmware, 0, 50, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 10);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectFirmware, 0, 400, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 50);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectSysResources, 0, 500, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);

  // A successful cleanup leaves it running until complete
  prv_put_bytes(PebblePutBytesEventTypeCleanup, ObjectSysResources, 0, 0, false);
  pbl_test_assert(firmware_update_is_in_progress());

  prv_system_message(PebbleSystemMessageFirmwareUpdateComplete, 0, 0);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);
  // No runlevel change: a reboot follows
  pbl_test_assert_eq(services_set_runlevel_fake.call_count, 1);
}

PBL_TEST(firmware_update, unknown_total_size) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 0);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectFirmware, 0, 400, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);
}

PBL_TEST(firmware_update, legacy_progress) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStartLegacy, 0, 0);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);

  // Firmware and resources each count for half
  prv_put_bytes(PebblePutBytesEventTypeStart, ObjectFirmware, 0, 0, false);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectFirmware, 60, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 30);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectSysResources, 40, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 50);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectFirmware, 200, 0, false);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectSysResources, 200, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);

  // Other objects are not counted
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectWatchApp, 10, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);
}

PBL_TEST(firmware_update, legacy_recovery_progress) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStartLegacy, 0, 0);
  prv_put_bytes(PebblePutBytesEventTypeStart, ObjectRecovery, 0, 0, false);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectRecovery, 70, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 70);
  prv_put_bytes(PebblePutBytesEventTypeProgress, ObjectRecovery, 150, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);
}

PBL_TEST(firmware_update, failed_message) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 10);
  prv_system_message(PebbleSystemMessageFirmwareUpdateFailed, 0, 0);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateFailed);
  pbl_test_assert(!firmware_update_is_in_progress());
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_Normal);

  // A new update may start after a failure
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 10);
  pbl_test_assert(firmware_update_is_in_progress());
}

PBL_TEST(firmware_update, put_bytes_failure) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 10);
  prv_put_bytes(PebblePutBytesEventTypeCleanup, ObjectFirmware, 0, 0, true);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateFailed);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_Normal);
}

PBL_TEST(firmware_update, put_bytes_init_timeout) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 10);
  prv_put_bytes(PebblePutBytesEventTypeInitTimeout, ObjectUnknown, 0, 0, false);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateFailed);
}

PBL_TEST(firmware_update, finish_while_busy) {
  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 10);
  pbl_sem_take_fake.return_val = -EBUSY;
  prv_system_message(PebbleSystemMessageFirmwareUpdateFailed, 0, 0);
  pbl_test_assert(firmware_update_is_in_progress());
}

PBL_TEST(firmware_update, put_bytes_ignored_when_not_updating) {
  prv_put_bytes(PebblePutBytesEventTypeCleanup, ObjectFirmware, 0, 0, true);
  prv_put_bytes(PebblePutBytesEventTypeInitTimeout, ObjectUnknown, 0, 0, false);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);
  pbl_test_assert_eq(services_set_runlevel_fake.call_count, 0);
}

PBL_TEST(firmware_update, other_events_ignored) {
  prv_system_message(PebbleSystemMessageFirmwareUpToDate, 0, 0);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);

  prv_system_message(PebbleSystemMessageFirmwareUpdateStart, 0, 10);
  prv_put_bytes(PebblePutBytesEventTypeInitTimeout + 1, ObjectFirmware, 0, 0, false);
  pbl_test_assert(firmware_update_is_in_progress());
}
