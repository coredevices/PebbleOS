/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/boot/bootbit.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/runlevel.h>
#include <pebble/system/factory_reset.h>
#include <pebble/system/reboot_reason.h>

// What the reset did, in order.
#define MAX_STEPS 64
static char s_steps[MAX_STEPS][32];
static size_t s_num_steps;

static void prv_step(const char *step) {
  pbl_test_assert_lt(s_num_steps, MAX_STEPS);
  strncpy(s_steps[s_num_steps++], step, sizeof(s_steps[0]) - 1);
}

static int prv_find_step(const char *step) {
  for (size_t i = 0; i < s_num_steps; i++) {
    if (strcmp(s_steps[i], step) == 0) {
      return (int)i;
    }
  }
  return -1;
}

void pbl_sys_work_block(bool block) {
  pbl_test_assert(block);
  prv_step("work_block");
}

void launcher_block_popups(bool block) {
  pbl_test_assert(block);
  prv_step("block_popups");
}

void worker_manager_disable(void) {
  prv_step("worker_disable");
}

void event_service_clear_process_subscriptions(PebbleTask task) {
  pbl_test_assert_eq(task, PebbleTask_App);
  prv_step("clear_subscriptions");
}

static int s_prf_store_wipe_ret;

int pbl_bt_prf_store_wipe(void) {
  prv_step("prf_store_wipe");
  return s_prf_store_wipe_ret;
}

void services_set_runlevel(RunLevel runlevel) {
  pbl_test_assert_eq(runlevel, RunLevel_BareMinimum);
  prv_step("runlevel");
}

void app_idle_timeout_stop(void) {
  prv_step("idle_timeout_stop");
}

static PebbleProcessMd s_worker_md;
static int s_worker_alive_polls;

const PebbleProcessMd *worker_manager_get_current_worker_md(void) {
  return (s_worker_alive_polls > 0) ? &s_worker_md : nullptr;
}

void pbl_sleep_ms(uint32_t ms) {
  s_worker_alive_polls--;
  prv_step("sleep");
}

void clock_timezone_clear(void) {
  prv_step("timezone_clear");
}

int bootbit_set(enum bootbit bit) {
  pbl_test_assert_eq(bit, BOOTBIT_FORCE_PRF);
  prv_step("force_prf");
  return 0;
}

void firmware_storage_invalidate_firmware_slot(uint8_t slot) {
  prv_step(slot == 0 ? "invalidate_0" : "invalidate_1");
}

int pbl_fs_format(const char *mnt_point) {
  pbl_test_assert_str_eq(mnt_point, "/");
  prv_step("format");
  return 0;
}

void timeline_event_deinit(void) {
  prv_step("timeline_deinit");
}

void reminder_db_deinit(void) {
  prv_step("reminder_db_deinit");
}

void pin_db_deinit(void) {
  prv_step("pin_db_deinit");
}

void pbl_task_wdt_suspend(uint32_t timeout_ms) {
  prv_step("wdt_suspend");
}

// The files in the root directory.
static const char *s_files[4];
static size_t s_num_files;
static size_t s_next_file;
static bool s_opendir_fails;
static char s_unlinked[4][PBL_FS_NAME_MAX + 2];
static size_t s_num_unlinked;

int pbl_fs_opendir(struct pbl_fs_dir *dir, const char *path) {
  pbl_test_assert_str_eq(path, "/");
  if (s_opendir_fails) {
    return -EIO;
  }
  s_next_file = 0;
  prv_step("opendir");
  return 0;
}

int pbl_fs_readdir(struct pbl_fs_dir *dir, struct pbl_fs_dirent *entry) {
  *entry = (struct pbl_fs_dirent){};
  if (s_next_file < s_num_files) {
    strcpy(entry->name, s_files[s_next_file++]);
  }
  return 0;
}

int pbl_fs_unlink(const char *path) {
  pbl_test_assert_lt(s_num_unlinked, PBL_ARRAY_SIZE(s_unlinked));
  strcpy(s_unlinked[s_num_unlinked++], path);
  return 0;
}

int pbl_fs_closedir(struct pbl_fs_dir *dir) {
  prv_step("closedir");
  return 0;
}

static RebootReason s_reboot_reason;

void reboot_reason_set(RebootReason *reason) {
  s_reboot_reason = *reason;
}

[[noreturn]] void pbl_reboot(void) {
  prv_step("reboot");
  pbl_test_panic();
  pbl_test_fail("unexpected reboot");
  abort();
}

[[noreturn]] void pbl_power_off(void) {
  prv_step("power_off");
  pbl_test_panic();
  pbl_test_fail("unexpected power off");
  abort();
}

// Not in the header.
void close_db_files(void);
void factory_reset_set_reason_and_reset(void);

PBL_TEST_SETUP(factory_reset) {
  s_num_steps = 0;
  s_prf_store_wipe_ret = 0;
  s_worker_alive_polls = 0;
  s_num_files = 0;
  s_opendir_fails = false;
  s_num_unlinked = 0;
  s_reboot_reason = (RebootReason){};
}

PBL_TEST(factory_reset, set_reason_and_reset) {
  pbl_test_assert_panic(factory_reset_set_reason_and_reset());
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_FactoryResetReset);
  pbl_test_assert_eq(prv_find_step("reboot"), 0);
}

PBL_TEST(factory_reset, full) {
  s_worker_alive_polls = 2;
  pbl_test_assert_panic(factory_reset(false));
  pbl_test_assert(factory_reset_ongoing());

  static const char *const expected[] = {
    "work_block",          "block_popups",   "worker_disable",
    "clear_subscriptions", "prf_store_wipe", "runlevel",
    "idle_timeout_stop",   "sleep",          "sleep",
    "timezone_clear",      "force_prf",      "invalidate_0",
    "invalidate_1",        "format",         "reboot",
  };
  pbl_test_assert_eq(s_num_steps, PBL_ARRAY_SIZE(expected));
  for (size_t i = 0; i < PBL_ARRAY_SIZE(expected); i++) {
    pbl_test_assert_str_eq(s_steps[i], expected[i]);
  }
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_FactoryResetReset);
}

PBL_TEST(factory_reset, full_with_shutdown) {
  s_prf_store_wipe_ret = -EIO;
  pbl_test_assert_panic(factory_reset(true));
  pbl_test_assert_gt(prv_find_step("format"), 0);
  pbl_test_assert_eq(prv_find_step("power_off"), (int)s_num_steps - 1);
  pbl_test_assert_eq(prv_find_step("reboot"), -1);
}

PBL_TEST(factory_reset, close_db_files) {
  // The first test to run: no reset started yet.
  pbl_test_assert(!factory_reset_ongoing());
  close_db_files();
  pbl_test_assert_eq(s_num_steps, 3);
  pbl_test_assert_str_eq(s_steps[0], "timeline_deinit");
  pbl_test_assert_str_eq(s_steps[1], "reminder_db_deinit");
  pbl_test_assert_str_eq(s_steps[2], "pin_db_deinit");
}

PBL_TEST(factory_reset, fast_removes_files) {
  s_files[0] = "pindb";
  s_files[1] = "appdb";
  s_num_files = 2;
  pbl_test_assert_panic(factory_reset_fast(nullptr));
  pbl_test_assert(factory_reset_ongoing());

  pbl_test_assert_eq(prv_find_step("wdt_suspend"), 0);
  pbl_test_assert_lt(prv_find_step("pin_db_deinit"), prv_find_step("work_block"));
  pbl_test_assert_lt(prv_find_step("timezone_clear"), prv_find_step("opendir"));
  pbl_test_assert_lt(prv_find_step("closedir"), prv_find_step("reboot"));
  pbl_test_assert_eq(prv_find_step("format"), -1);
  pbl_test_assert_eq(prv_find_step("force_prf"), -1);

  pbl_test_assert_eq(s_num_unlinked, 2);
  pbl_test_assert_str_eq(s_unlinked[0], "/pindb");
  pbl_test_assert_str_eq(s_unlinked[1], "/appdb");
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_FactoryResetReset);
}

PBL_TEST(factory_reset, fast_without_root_directory) {
  s_opendir_fails = true;
  pbl_test_assert_panic(factory_reset_fast(nullptr));
  pbl_test_assert_eq(s_num_unlinked, 0);
  pbl_test_assert_eq(prv_find_step("closedir"), -1);
  pbl_test_assert_gt(prv_find_step("reboot"), 0);
}
