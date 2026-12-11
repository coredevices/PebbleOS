/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/pp/session.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/apps/core/progress_ui.h>
#include <pebble/boot/bootbit.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/runlevel.h>
#include <pebble/system/fw_reset.h>
#include <pebble/system/reboot_reason.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(int, bootbit_set, enum bootbit);
FAKE_VOID_FUNC(services_set_runlevel, RunLevel);
FAKE_VOID_FUNC(factory_reset, bool);
FAKE_VOID_FUNC(modal_manager_pop_all);

void reset_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                 size_t length);

static RebootReason s_reboot_reason;
static int s_num_reboots;
static int s_num_core_dumps;
static bool s_core_dump_forced;

void reboot_reason_set(RebootReason *reason) {
  s_reboot_reason = *reason;
}

[[noreturn]] void pbl_reboot(void) {
  s_num_reboots++;
  pbl_test_panic();
  pbl_test_fail("unexpected reboot");
  abort();
}

[[noreturn]] void reset_with_core_dump(bool is_forced) {
  s_num_core_dumps++;
  s_core_dump_forced = is_forced;
  pbl_test_panic();
  pbl_test_fail("unexpected core dump");
  abort();
}

static void (*s_callback)(void *data);
static void *s_callback_data;

void launcher_task_add_callback(void (*callback)(void *data), void *data) {
  s_callback = callback;
  s_callback_data = data;
}

static const PebbleProcessMd s_progress_ui_md;

const PebbleProcessMd *progress_ui_app_get_info(void) {
  return &s_progress_ui_md;
}

static AppLaunchConfig s_launch_config;
static int s_num_launches;

bool app_manager_launch_new_app(const AppLaunchConfig *config) {
  s_launch_config = *config;
  s_num_launches++;
  return true;
}

static void prv_receive(uint8_t cmd) {
  reset_protocol_msg_callback(nullptr, &cmd, 1);
}

PBL_TEST_SETUP(fw_reset) {
  RESET_FAKE(bootbit_set);
  RESET_FAKE(services_set_runlevel);
  RESET_FAKE(factory_reset);
  RESET_FAKE(modal_manager_pop_all);
  FFF_RESET_HISTORY();
  s_reboot_reason = (RebootReason){};
  s_num_reboots = 0;
  s_num_core_dumps = 0;
  s_core_dump_forced = false;
  s_callback = nullptr;
  s_num_launches = 0;
}

PBL_TEST(fw_reset, into_prf) {
  pbl_test_assert_panic(fw_reset_into_prf());
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_PrfReset);
  pbl_test_assert_eq(bootbit_set_fake.arg0_val, BOOTBIT_FORCE_PRF);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_BareMinimum);
  pbl_test_assert_eq(s_num_reboots, 1);
}

PBL_TEST(fw_reset, normal_reset) {
  pbl_test_assert_panic(prv_receive(0x00));
  pbl_test_assert_eq(s_num_reboots, 1);
  pbl_test_assert_eq(bootbit_set_fake.call_count, 0);
}

PBL_TEST(fw_reset, core_dump) {
  pbl_test_assert_panic(prv_receive(0x01));
  pbl_test_assert_eq(s_num_core_dumps, 1);
  pbl_test_assert(s_core_dump_forced);
}

PBL_TEST(fw_reset, recovery) {
  pbl_test_assert_panic(prv_receive(0xff));
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_PrfReset);
  pbl_test_assert_eq(bootbit_set_fake.arg0_val, BOOTBIT_FORCE_PRF);
}

PBL_TEST(fw_reset, factory_reset) {
  prv_receive(0xfe);
  pbl_test_assert_eq(factory_reset_fake.call_count, 1);
  pbl_test_assert(!factory_reset_fake.arg0_val);

  // Main shows the progress while the reset runs.
  pbl_test_assert(s_callback);
  s_callback(s_callback_data);
  pbl_test_assert_eq(modal_manager_pop_all_fake.call_count, 1);
  pbl_test_assert_eq(s_num_launches, 1);
  pbl_test_assert_ptr_eq(s_launch_config.md, &s_progress_ui_md);
  pbl_test_assert(s_launch_config.restart);
  const ProgressUIAppArgs *args = s_launch_config.common.args;
  pbl_test_assert_eq(args->progress_source, PROGRESS_UI_SOURCE_FACTORY_RESET);
}

PBL_TEST(fw_reset, invalid) {
  prv_receive(0x42);
  pbl_test_assert_eq(s_num_reboots, 0);
  pbl_test_assert_eq(factory_reset_fake.call_count, 0);
}
