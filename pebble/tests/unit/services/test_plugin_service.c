/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/util/uuid.h>

#include <fake_kernel_malloc.h>
#include <fake_pebble_tasks.h>
#include <pbl_test.h>
#include <pebble/applib/plugin_service_private.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/plugin_service.h>
#include <pebble/syscalls.h>
#include <stubs_kernel_syscall.h>

// Events a process may leave untaken, as in the service
#define MAX_PENDING 8

#define APP_UUID                                                                               \
  UuidMake(0xa8, 0xc5, 0x63, 0x17, 0xa2, 0x89, 0x46, 0x5c, 0xbe, 0xf1, 0x5b, 0x98, 0x0d, 0xfd, \
           0xb0, 0x8a)
#define OTHER_UUID                                                                             \
  UuidMake(0x1b, 0x5e, 0x0d, 0x44, 0x9c, 0x1f, 0x4a, 0x7e, 0x8d, 0x02, 0x6a, 0x3c, 0x55, 0x90, \
           0x7f, 0x21)

// Processes: the app and the worker run the same app unless a test changes one
////////////////////////////////////////////////////////////////

static const PebbleProcessMd s_md = {.uuid = APP_UUID};
static const PebbleProcessMd s_other_md = {.uuid = OTHER_UUID};
static const PebbleProcessMd *s_app_md;
static const PebbleProcessMd *s_worker_md;
static bool s_from_user;

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return s_app_md;
}

const PebbleProcessMd *worker_manager_get_current_worker_md(void) {
  return s_worker_md;
}

const PebbleProcessMd *sys_process_manager_get_current_process_md(void) {
  return (pebble_task_get_current() == PebbleTask_Worker) ? s_worker_md : s_app_md;
}

// Process queues: keep what the service posts
////////////////////////////////////////////////////////////////

#define MAX_POSTED 16

static struct {
  PebbleTask task;
  void *token;
} s_posted[MAX_POSTED];
static int s_num_posted;
static bool s_queue_full;

void plugin_service__received(void *token) {
}

bool process_manager_try_call(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
  pbl_test_assert_ptr_eq(fn, plugin_service__received);
  if (s_queue_full) {
    return false;
  }
  pbl_test_assert(s_num_posted < MAX_POSTED);
  s_posted[s_num_posted].task = task;
  s_posted[s_num_posted].token = data;
  s_num_posted++;
  return true;
}

// Helpers
////////////////////////////////////////////////////////////////

static uint16_t prv_get_index(PebbleTask task) {
  stub_pebble_tasks_set_current(task);
  const int16_t index = sys_plugin_service_get_index(nullptr);
  pbl_test_assert(index >= 0);
  return (uint16_t)index;
}

static uint16_t prv_subscribe(PebbleTask task) {
  const uint16_t index = prv_get_index(task);
  sys_plugin_service_subscribe(index, true);
  return index;
}

static void prv_send(PebbleTask task, uint16_t index, uint8_t type) {
  stub_pebble_tasks_set_current(task);
  const PluginEventData data = {.data0 = type};
  sys_plugin_service_send(index, type, &data);
}

static bool prv_take(PebbleTask task, void *token, uint16_t *index, PluginEventData *data) {
  stub_pebble_tasks_set_current(task);
  uint8_t type = 0;
  return sys_plugin_service_take(token, index, &type, data);
}

static bool prv_take_any(PebbleTask task, void *token) {
  uint16_t index = 0;
  PluginEventData data = {};
  return prv_take(task, token, &index, &data);
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(plugin_service) {
  fake_kernel_malloc_init();
  fake_kernel_malloc_enable_stats(true);
  stubs_syscall_init();
  s_app_md = &s_md;
  s_worker_md = &s_md;
  s_from_user = true;
  s_num_posted = 0;
  s_queue_full = false;
}

PBL_TEST_TEARDOWN(plugin_service) {
  plugin_service_clear_task(PebbleTask_App);
  plugin_service_clear_task(PebbleTask_Worker);
}

PBL_TEST(plugin_service, unprivileged_processes_only_use_their_own_service) {
  const Uuid other = OTHER_UUID;
  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert_eq(sys_plugin_service_get_index(&other), -1);

  const uint16_t index = prv_subscribe(PebbleTask_App);
  pbl_test_assert_eq(prv_get_index(PebbleTask_Worker), index);

  pbl_test_assert_panic(prv_send(PebbleTask_App, index + 1, 0));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_plugin_service_subscribe(index + 1, true));
  assert_syscall_failed();
  pbl_test_assert_eq(s_num_posted, 0);
}

PBL_TEST(plugin_service, delivers_only_to_subscribed_tasks) {
  const uint16_t index = prv_get_index(PebbleTask_Worker);
  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, 0);

  prv_subscribe(PebbleTask_App);
  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, 1);
  pbl_test_assert_eq(s_posted[0].task, PebbleTask_App);

  // The sender gets its own events once subscribed
  prv_subscribe(PebbleTask_Worker);
  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, 3);
  pbl_test_assert_eq(s_posted[1].task, PebbleTask_App);
  pbl_test_assert_eq(s_posted[2].task, PebbleTask_Worker);

  stub_pebble_tasks_set_current(PebbleTask_App);
  sys_plugin_service_subscribe(index, false);
  prv_send(PebbleTask_App, index, 0);
  pbl_test_assert_eq(s_num_posted, 4);
  pbl_test_assert_eq(s_posted[3].task, PebbleTask_Worker);
}

PBL_TEST(plugin_service, not_delivered_to_the_process_of_another_app) {
  const uint16_t index = prv_subscribe(PebbleTask_Worker);

  // A privileged app may subscribe to the service of another app, but gets none of its events
  s_app_md = &s_other_md;
  s_from_user = false;
  stub_pebble_tasks_set_current(PebbleTask_App);
  sys_plugin_service_subscribe(index, true);
  s_from_user = true;

  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, 1);
  pbl_test_assert_eq(s_posted[0].task, PebbleTask_Worker);
}

PBL_TEST(plugin_service, taken_once_by_its_task) {
  const uint16_t index = prv_subscribe(PebbleTask_App);
  prv_send(PebbleTask_Worker, index, 7);
  pbl_test_assert_eq(s_num_posted, 1);
  void *token = s_posted[0].token;

  pbl_test_assert(!prv_take_any(PebbleTask_Worker, token));
  pbl_test_assert(!prv_take_any(PebbleTask_App, &s_posted));

  uint16_t taken_index = 0;
  PluginEventData data = {};
  pbl_test_assert(prv_take(PebbleTask_App, token, &taken_index, &data));
  pbl_test_assert_eq(taken_index, index);
  pbl_test_assert_eq(data.data0, 7);

  pbl_test_assert(!prv_take_any(PebbleTask_App, token));
}

PBL_TEST(plugin_service, drops_events_of_a_process_that_takes_none) {
  const uint16_t index = prv_subscribe(PebbleTask_App);
  fake_kernel_malloc_mark();

  for (int i = 0; i < MAX_PENDING + 2; i++) {
    prv_send(PebbleTask_Worker, index, 0);
  }
  pbl_test_assert_eq(s_num_posted, MAX_PENDING);

  // Taking one makes room for another
  pbl_test_assert(prv_take_any(PebbleTask_App, s_posted[0].token));
  prv_send(PebbleTask_Worker, index, 0);
  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, MAX_PENDING + 1);

  plugin_service_clear_task(PebbleTask_App);
  fake_kernel_malloc_mark_assert_equal();
}

PBL_TEST(plugin_service, drops_events_a_full_queue_refuses) {
  const uint16_t index = prv_subscribe(PebbleTask_App);
  fake_kernel_malloc_mark();

  s_queue_full = true;
  for (int i = 0; i < MAX_PENDING; i++) {
    prv_send(PebbleTask_Worker, index, 0);
  }
  fake_kernel_malloc_mark_assert_equal();

  // None of them is left pending
  s_queue_full = false;
  for (int i = 0; i < MAX_PENDING; i++) {
    prv_send(PebbleTask_Worker, index, 0);
  }
  pbl_test_assert_eq(s_num_posted, MAX_PENDING);
}

PBL_TEST(plugin_service, cleared_when_the_task_exits) {
  const uint16_t index = prv_subscribe(PebbleTask_App);
  fake_kernel_malloc_mark();
  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, 1);

  plugin_service_clear_task(PebbleTask_App);
  fake_kernel_malloc_mark_assert_equal();
  pbl_test_assert(!prv_take_any(PebbleTask_App, s_posted[0].token));

  // The next app on the task is not subscribed
  prv_send(PebbleTask_Worker, index, 0);
  pbl_test_assert_eq(s_num_posted, 1);
}
