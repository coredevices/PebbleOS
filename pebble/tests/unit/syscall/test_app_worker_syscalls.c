/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pebble_tasks.h"
#include "stubs_syscall_internal.h"

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/app_launch_reason.h>
#include <pebble/applib/app_worker.h>
#include <pebble/popups/switch_worker_ui.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/syscall/syscall.h>
#include <pebble/ui/modals/modal_manager.h>

DEFINE_FFF_GLOBALS;

FAKE_VOID_FUNC(worker_manager_put_launch_worker_event, AppInstallId);
FAKE_VOID_FUNC(worker_manager_set_default_install_id, AppInstallId);
FAKE_VOID_FUNC(process_manager_put_kill_process_event, PebbleTask, bool);
FAKE_VOID_FUNC(switch_worker_confirm, AppInstallId, bool, WindowStack *);
FAKE_VALUE_FUNC(WindowStack *, modal_manager_get_window_stack, ModalPriority);

static bool s_from_user;

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}

static PebbleProcessMd s_app_md = {.uuid = {0xaa}, .has_worker = true};
static PebbleProcessMd s_worker_md;
static const PebbleProcessMd *s_current_worker_md;
static ProcessContext s_app_context = {.app_md = &s_app_md, .install_id = 11};
static ProcessContext s_worker_context = {.install_id = 22};

bool process_manager_get_uuid(PebbleTask task, Uuid *uuid) {
  const PebbleProcessMd *md = task == PebbleTask_App ? &s_app_md : s_current_worker_md;
  if (!md) {
    return false;
  }
  *uuid = md->uuid;
  return true;
}

ProcessContext *app_manager_get_task_context(void) {
  return &s_app_context;
}

ProcessContext *worker_manager_get_task_context(void) {
  return &s_worker_context;
}

static void (*s_callback)(void *data);
static void *s_callback_data;

void launcher_task_add_callback(void (*callback)(void *data), void *data) {
  s_callback = callback;
  s_callback_data = data;
}

static AppLaunchEventConfig s_launch;
static int s_num_launches;

void app_manager_put_launch_app_event(const AppLaunchEventConfig *config) {
  s_launch = *config;
  s_num_launches++;
}

PBL_TEST_SETUP(app_worker_syscalls) {
  RESET_FAKE(worker_manager_put_launch_worker_event);
  RESET_FAKE(worker_manager_set_default_install_id);
  RESET_FAKE(process_manager_put_kill_process_event);
  RESET_FAKE(switch_worker_confirm);
  RESET_FAKE(modal_manager_get_window_stack);
  FFF_RESET_HISTORY();
  stubs_syscall_init();
  stub_pebble_tasks_set_current(PebbleTask_App);
  s_from_user = true;
  s_app_md.has_worker = true;
  s_worker_md = (PebbleProcessMd){.uuid = {0xaa}};
  s_current_worker_md = nullptr;
  s_callback = nullptr;
  s_num_launches = 0;
}

PBL_TEST(app_worker_syscalls, is_running) {
  pbl_test_assert(!sys_app_worker_is_running());
  s_current_worker_md = &s_worker_md;
  pbl_test_assert(sys_app_worker_is_running());
  // The worker of another app.
  s_worker_md.uuid = (Uuid){0xbb};
  pbl_test_assert(!sys_app_worker_is_running());
}

PBL_TEST(app_worker_syscalls, launch) {
  pbl_test_assert_eq(sys_app_worker_launch(), APP_WORKER_RESULT_SUCCESS);
  pbl_test_assert_eq(worker_manager_put_launch_worker_event_fake.arg0_val, 11);
  pbl_test_assert_eq(worker_manager_set_default_install_id_fake.arg0_val, 11);
}

PBL_TEST(app_worker_syscalls, launch_without_worker) {
  s_app_md.has_worker = false;
  pbl_test_assert_eq(sys_app_worker_launch(), APP_WORKER_RESULT_NO_WORKER);
  pbl_test_assert_eq(worker_manager_put_launch_worker_event_fake.call_count, 0);
}

PBL_TEST(app_worker_syscalls, launch_already_running) {
  s_current_worker_md = &s_worker_md;
  pbl_test_assert_eq(sys_app_worker_launch(), APP_WORKER_RESULT_ALREADY_RUNNING);
  pbl_test_assert_eq(worker_manager_put_launch_worker_event_fake.call_count, 0);
}

PBL_TEST(app_worker_syscalls, launch_asks_to_switch) {
  s_worker_md.uuid = (Uuid){0xbb};
  s_current_worker_md = &s_worker_md;
  pbl_test_assert_eq(sys_app_worker_launch(), APP_WORKER_RESULT_ASKING_CONFIRMATION);
  pbl_test_assert_eq(worker_manager_put_launch_worker_event_fake.call_count, 0);

  // Main shows the confirmation.
  WindowStack stack;
  modal_manager_get_window_stack_fake.return_val = &stack;
  pbl_test_assert(s_callback);
  s_callback(s_callback_data);
  pbl_test_assert_eq(modal_manager_get_window_stack_fake.arg0_val, ModalPriorityGeneric);
  pbl_test_assert_eq(switch_worker_confirm_fake.arg0_val, 11);
  pbl_test_assert(!switch_worker_confirm_fake.arg1_val);
  pbl_test_assert_ptr_eq(switch_worker_confirm_fake.arg2_val, &stack);
}

PBL_TEST(app_worker_syscalls, kill) {
  pbl_test_assert_eq(sys_app_worker_kill(), APP_WORKER_RESULT_NOT_RUNNING);

  s_current_worker_md = &s_worker_md;
  pbl_test_assert_eq(sys_app_worker_kill(), APP_WORKER_RESULT_SUCCESS);
  pbl_test_assert_eq(process_manager_put_kill_process_event_fake.arg0_val, PebbleTask_Worker);
  pbl_test_assert(process_manager_put_kill_process_event_fake.arg1_val);

  // Not another app's worker.
  s_worker_md.uuid = (Uuid){0xbb};
  pbl_test_assert_eq(sys_app_worker_kill(), APP_WORKER_RESULT_DIFFERENT_APP);
  pbl_test_assert_eq(process_manager_put_kill_process_event_fake.call_count, 1);
}

PBL_TEST(app_worker_syscalls, launch_app_for_worker) {
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  sys_launch_app_for_worker();
  pbl_test_assert_eq(s_num_launches, 1);
  pbl_test_assert_eq(s_launch.id, 22);
  pbl_test_assert_eq(s_launch.common.reason, APP_LAUNCH_WORKER);
}

PBL_TEST(app_worker_syscalls, launch_app_for_worker_only_from_worker) {
  pbl_test_assert_panic(sys_launch_app_for_worker());
  assert_syscall_failed();
  pbl_test_assert_eq(s_num_launches, 0);

  // Privileged callers may.
  s_from_user = false;
  sys_launch_app_for_worker();
  pbl_test_assert_eq(s_num_launches, 1);
}
