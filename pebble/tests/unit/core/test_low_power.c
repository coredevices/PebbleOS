/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/kernel/work.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/apps/prf/low_power.h>
#include <pebble/core/low_power.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/runlevel.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(bool, pbl_delayed_work_reschedule, struct pbl_workq *, struct pbl_delayed_work *,
                pbl_timeout_t);
FAKE_VOID_FUNC(worker_manager_disable);
FAKE_VOID_FUNC(worker_manager_enable);
FAKE_VOID_FUNC(services_set_runlevel, RunLevel);
FAKE_VOID_FUNC(app_manager_close_current_app, bool);
FAKE_VALUE_FUNC(bool, mfg_is_mfg_mode);

static int s_num_power_offs;

[[noreturn]] void pbl_power_off(void) {
  s_num_power_offs++;
  pbl_test_panic();
  pbl_test_fail("unexpected power off");
  abort();
}

static void (*s_callback)(void *data);

void launcher_task_add_callback(void (*callback)(void *data), void *data) {
  s_callback = callback;
}

static const PebbleProcessMd s_low_power_md;

const PebbleProcessMd *prf_low_power_app_get_info(void) {
  return &s_low_power_md;
}

static AppLaunchConfig s_launch_config;
static int s_num_launches;

bool app_manager_launch_new_app(const AppLaunchConfig *config) {
  s_launch_config = *config;
  s_num_launches++;
  return true;
}

// The debounce timer fires, then Main runs the callback it posts.
static void prv_settle(void) {
  pbl_test_assert(pbl_delayed_work_reschedule_fake.call_count > 0);
  struct pbl_delayed_work *dwork = pbl_delayed_work_reschedule_fake.arg1_val;
  s_callback = nullptr;
  dwork->work.fn(&dwork->work);
  pbl_test_assert(s_callback);
  s_callback(nullptr);
}

PBL_TEST_SETUP(low_power) {
  RESET_FAKE(pbl_delayed_work_reschedule);
  RESET_FAKE(worker_manager_disable);
  RESET_FAKE(worker_manager_enable);
  RESET_FAKE(services_set_runlevel);
  RESET_FAKE(app_manager_close_current_app);
  RESET_FAKE(mfg_is_mfg_mode);
  FFF_RESET_HISTORY();
  s_num_power_offs = 0;
  s_num_launches = 0;
}

PBL_TEST_TEARDOWN(low_power) {
  // Leave low power for the next test.
  if (low_power_is_active()) {
    low_power_exit();
    prv_settle();
  }
}

PBL_TEST(low_power, enter_and_exit) {
  pbl_test_assert(!low_power_is_active());
  low_power_enter();
  pbl_test_assert(low_power_is_active());
  pbl_test_assert_ptr_eq(pbl_delayed_work_reschedule_fake.arg0_val, &pbl_sys_workq_high);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.arg2_val.ticks, PBL_MSEC(3000).ticks);
  // Nothing changes until the state settles.
  pbl_test_assert_eq(services_set_runlevel_fake.call_count, 0);

  prv_settle();
  pbl_test_assert_eq(worker_manager_disable_fake.call_count, 1);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_LowPower);

  low_power_exit();
  pbl_test_assert(!low_power_is_active());
  prv_settle();
  pbl_test_assert_eq(worker_manager_enable_fake.call_count, 1);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_Normal);
}

PBL_TEST(low_power, bounce_settles_unchanged) {
  low_power_enter();
  low_power_exit();
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 2);
  prv_settle();
  pbl_test_assert_eq(services_set_runlevel_fake.call_count, 0);
  pbl_test_assert_eq(worker_manager_disable_fake.call_count, 0);
  pbl_test_assert_eq(worker_manager_enable_fake.call_count, 0);
}

PBL_TEST(low_power, standby_powers_off) {
  pbl_test_assert_panic(low_power_standby());
  pbl_test_assert_eq(s_num_power_offs, 1);
}

#ifdef CONFIG_SHELL_PRF
PBL_TEST(low_power, prf_shows_low_power_app) {
  low_power_enter();
  pbl_test_assert_eq(s_num_launches, 1);
  pbl_test_assert_ptr_eq(s_launch_config.md, &s_low_power_md);

  low_power_exit();
  pbl_test_assert_eq(app_manager_close_current_app_fake.call_count, 1);
  pbl_test_assert(app_manager_close_current_app_fake.arg0_val);
  prv_settle();
}

PBL_TEST(low_power, mfg_mode) {
  mfg_is_mfg_mode_fake.return_val = true;
  low_power_enter();
  pbl_test_assert(!low_power_is_active());
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 0);
  pbl_test_assert_eq(s_num_launches, 0);

  // Leaving low power keeps the app open.
  mfg_is_mfg_mode_fake.return_val = false;
  low_power_enter();
  prv_settle();
  mfg_is_mfg_mode_fake.return_val = true;
  low_power_exit();
  pbl_test_assert(!low_power_is_active());
  pbl_test_assert_eq(app_manager_close_current_app_fake.call_count, 0);
  prv_settle();
}
#endif
