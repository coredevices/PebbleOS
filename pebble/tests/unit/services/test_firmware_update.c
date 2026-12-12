/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/sem.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/apps/core/progress_ui.h>
#include <pebble/core/event_loop.h>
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

static int s_num_main_calls;

void main_work_call_copy(pbl_work_call_fn_t fn, const void *data, size_t size) {
  s_num_main_calls++;
  fn((void *)data);
}

static void prv_system_message(enum firmware_update_msg_type type, uint32_t transferred,
                               uint32_t total) {
  const struct firmware_update_msg msg = {
    .type = type,
    .bytes_transferred = transferred,
    .total_transfer_size = total,
  };
  firmware_update_handle_message(&msg);
}

static void prv_put_bytes(enum put_bytes_report_type type, PutBytesObjectType object,
                          uint8_t percent, uint32_t bytes, bool failed) {
  const struct put_bytes_report report = {
    .type = type,
    .progress_percent = percent,
    .object_type = object,
    .failed = failed,
    .bytes_transferred = bytes,
  };
  firmware_update_handle_put_bytes(&report);
}

PBL_TEST_SETUP(firmware_update) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  progress_ui_app_get_info_fake.return_val = &s_progress_md;
  s_num_main_calls = 0;
  firmware_update_init();
}

PBL_TEST_TEARDOWN(firmware_update) {
  pbl_sem_take_fake.return_val = 0;
  prv_system_message(FIRMWARE_UPDATE_MSG_COMPLETE, 0, 0);
}

PBL_TEST(firmware_update, start) {
  pbl_test_assert(!firmware_update_is_in_progress());
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);

  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 1000);

  // Handled on Main
  pbl_test_assert_eq(s_num_main_calls, 1);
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
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 1000);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 1);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.call_count, 2);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateRunning);
}

PBL_TEST(firmware_update, start_on_critical_battery) {
  battery_monitor_critical_lockout_fake.return_val = true;
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 1000);
  pbl_test_assert(!firmware_update_is_in_progress());
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateCancelled);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateCancelled);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 0);
}

PBL_TEST(firmware_update, start_while_busy) {
  pbl_sem_take_fake.return_val = -EBUSY;
  prv_system_message(FIRMWARE_UPDATE_MSG_START_LEGACY, 0, 0);
  pbl_test_assert_eq(system_message_send_firmware_start_response_fake.arg0_val,
                     FirmwareUpdateStopped);
  pbl_test_assert_eq(app_manager_launch_new_app_fake.call_count, 0);
  pbl_test_assert_eq(pbl_sem_give_fake.call_count, 0);
}

PBL_TEST(firmware_update, progress_in_bytes) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 100, 1000);
  // Resumed
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 10);

  prv_put_bytes(PUT_BYTES_REPORT_START, ObjectFirmware, 0, 50, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 10);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectFirmware, 0, 400, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 50);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectSysResources, 0, 500, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);

  // A successful cleanup leaves it running until complete
  prv_put_bytes(PUT_BYTES_REPORT_CLEANUP, ObjectSysResources, 0, 0, false);
  pbl_test_assert(firmware_update_is_in_progress());

  prv_system_message(FIRMWARE_UPDATE_MSG_COMPLETE, 0, 0);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);
  // No runlevel change: a reboot follows
  pbl_test_assert_eq(services_set_runlevel_fake.call_count, 1);
}

PBL_TEST(firmware_update, unknown_total_size) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 0);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectFirmware, 0, 400, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);
}

PBL_TEST(firmware_update, legacy_progress) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START_LEGACY, 0, 0);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 0);

  // Firmware and resources each count for half
  prv_put_bytes(PUT_BYTES_REPORT_START, ObjectFirmware, 0, 0, false);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectFirmware, 60, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 30);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectSysResources, 40, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 50);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectFirmware, 200, 0, false);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectSysResources, 200, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);

  // Other objects are not counted
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectWatchApp, 10, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);
}

PBL_TEST(firmware_update, legacy_recovery_progress) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START_LEGACY, 0, 0);
  prv_put_bytes(PUT_BYTES_REPORT_START, ObjectRecovery, 0, 0, false);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectRecovery, 70, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 70);
  prv_put_bytes(PUT_BYTES_REPORT_PROGRESS, ObjectRecovery, 150, 0, false);
  pbl_test_assert_eq(firmware_update_get_percent_progress(), 100);
}

PBL_TEST(firmware_update, failed_message) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 10);
  prv_system_message(FIRMWARE_UPDATE_MSG_FAILED, 0, 0);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateFailed);
  pbl_test_assert(!firmware_update_is_in_progress());
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_Normal);

  // A new update may start after a failure
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 10);
  pbl_test_assert(firmware_update_is_in_progress());
}

PBL_TEST(firmware_update, put_bytes_failure) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 10);
  prv_put_bytes(PUT_BYTES_REPORT_CLEANUP, ObjectFirmware, 0, 0, true);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateFailed);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_Normal);
}

PBL_TEST(firmware_update, put_bytes_init_timeout) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 10);
  prv_put_bytes(PUT_BYTES_REPORT_INIT_TIMEOUT, ObjectUnknown, 0, 0, false);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateFailed);
}

PBL_TEST(firmware_update, finish_while_busy) {
  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 10);
  pbl_sem_take_fake.return_val = -EBUSY;
  prv_system_message(FIRMWARE_UPDATE_MSG_FAILED, 0, 0);
  pbl_test_assert(firmware_update_is_in_progress());
}

PBL_TEST(firmware_update, put_bytes_ignored_when_not_updating) {
  prv_put_bytes(PUT_BYTES_REPORT_CLEANUP, ObjectFirmware, 0, 0, true);
  prv_put_bytes(PUT_BYTES_REPORT_INIT_TIMEOUT, ObjectUnknown, 0, 0, false);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);
  pbl_test_assert_eq(services_set_runlevel_fake.call_count, 0);
}

PBL_TEST(firmware_update, other_events_ignored) {
  prv_system_message((enum firmware_update_msg_type)(FIRMWARE_UPDATE_MSG_FAILED + 1), 0, 0);
  pbl_test_assert_eq(firmware_update_current_status(), FirmwareUpdateStopped);

  prv_system_message(FIRMWARE_UPDATE_MSG_START, 0, 10);
  prv_put_bytes(PUT_BYTES_REPORT_INIT_TIMEOUT + 1, ObjectFirmware, 0, 0, false);
  pbl_test_assert(firmware_update_is_in_progress());
}
