/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_msgq.h"
#include "fake_pebble_tasks.h"

#include <stdlib.h>

#include <pbl/kernel/poll.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/core/main_queue.h>
#include <pebble/system/die.h>
#include <pebble/system/reboot_reason.h>

static RebootReason s_reboot_reason;
static int s_num_resets;

void reboot_reason_set(RebootReason *reason) {
  s_reboot_reason = *reason;
}

static int s_num_syscall_fails;

[[noreturn]] void pbl_syscall_fail(void) {
  s_num_syscall_fails++;
  pbl_test_panic();
  pbl_test_fail("unexpected syscall failure");
  abort();
}

[[noreturn]] void reset_due_to_software_failure(void) {
  s_num_resets++;
  pbl_test_panic();
  pbl_test_fail("unexpected reset");
  abort();
}

static bool s_in_isr;

bool pbl_in_isr(void) {
  return s_in_isr;
}

// Poll group: the members in order, and the queue to report regardless of contents.
#define MAX_MEMBERS 4
static struct pbl_msgq *s_members[MAX_MEMBERS];
static size_t s_num_members;
static struct pbl_msgq *s_forced_activation;

void pbl_poll_group_add(struct pbl_poll_group *g, struct pbl_msgq *q) {
  pbl_test_assert_lt(s_num_members, MAX_MEMBERS);
  s_members[s_num_members++] = q;
}

struct pbl_msgq *pbl_poll_group_wait(struct pbl_poll_group *g, pbl_timeout_t timeout) {
  if (s_forced_activation) {
    return s_forced_activation;
  }
  for (size_t i = 0; i < s_num_members; i++) {
    if (pbl_msgq_num_used(s_members[i]) > 0) {
      return s_members[i];
    }
  }
  return nullptr;
}

bool pbl_poll_group_is_empty(const struct pbl_poll_group *g) {
  for (size_t i = 0; i < s_num_members; i++) {
    if (pbl_msgq_num_used(s_members[i]) > 0) {
      return false;
    }
  }
  return true;
}

static struct pbl_workq *s_work_q;
static struct pbl_work *s_work;

void pbl_poll_group_set_work(struct pbl_poll_group *g, struct pbl_workq *q, struct pbl_work *work) {
  s_work_q = q;
  s_work = work;
}

// The queues, in the order main_queue_init() adds them.
#define FROM_MAIN_QUEUE   (s_members[0])
#define KERNEL_QUEUE      (s_members[1])
#define FROM_APP_QUEUE    (s_members[2])
#define FROM_WORKER_QUEUE (s_members[3])

// Calls run, in order.
#define MAX_RUNS 8
static char s_runs[MAX_RUNS];
static size_t s_num_runs;
static void *s_last_data;

static void prv_record(char name, void *data) {
  pbl_test_assert_lt(s_num_runs, MAX_RUNS);
  s_runs[s_num_runs++] = name;
  s_last_data = data;
}

static void prv_call_a(void *data) {
  prv_record('a', data);
}

static void prv_call_b(void *data) {
  prv_record('b', data);
}

static void prv_call_c(void *data) {
  prv_record('c', data);
}

static void prv_call_d(void *data) {
  prv_record('d', data);
}

// Run every queued call, returning the order they ran in.
static const char *prv_run_all(void) {
  s_num_runs = 0;
  while (main_queue_run_one()) {
  }
  pbl_test_assert_lt(s_num_runs, MAX_RUNS);
  s_runs[s_num_runs] = '\0';
  return s_runs;
}

PBL_TEST_SETUP(main_queue) {
  fake_msgq_reset();
  s_num_members = 0;
  s_forced_activation = nullptr;
  s_reboot_reason = (RebootReason){};
  s_num_resets = 0;
  s_num_syscall_fails = 0;
  s_in_isr = false;
  s_num_runs = 0;
  s_last_data = nullptr;
  stub_pebble_tasks_set_current(PebbleTask_Main);
  main_queue_init();
}

PBL_TEST_TEARDOWN(main_queue) {
  fake_msgq_reset();
}

PBL_TEST(main_queue, init_polls_every_queue) {
  pbl_test_assert_eq(s_num_members, 4);
}

PBL_TEST(main_queue, nothing_to_run) {
  pbl_test_assert(!main_queue_run_one());
  pbl_test_assert_eq(s_num_runs, 0);
}

PBL_TEST(main_queue, call_runs_with_its_data) {
  int data;
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  main_queue_call(prv_call_a, &data);
  pbl_test_assert_eq(pbl_msgq_num_used(KERNEL_QUEUE), 1);

  stub_pebble_tasks_set_current(PebbleTask_Main);
  pbl_test_assert(main_queue_run_one());
  pbl_test_assert_eq(s_num_runs, 1);
  pbl_test_assert_ptr_eq(s_last_data, &data);
  pbl_test_assert(!main_queue_run_one());
}

PBL_TEST(main_queue, pending) {
  pbl_test_assert(!main_queue_pending());
  main_queue_call(prv_call_a, nullptr);
  pbl_test_assert(main_queue_pending());
  pbl_test_assert(main_queue_run_one());
  pbl_test_assert(!main_queue_pending());

  main_queue_call_after_process(PebbleTask_Worker, prv_call_a, nullptr);
  pbl_test_assert(main_queue_pending());
}

PBL_TEST(main_queue, set_work) {
  static struct pbl_workq q;
  static struct pbl_work work;
  main_queue_set_work(&q, &work);
  pbl_test_assert_ptr_eq(s_work_q, &q);
  pbl_test_assert_ptr_eq(s_work, &work);
}

PBL_TEST(main_queue, main_calls_itself_first) {
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  main_queue_call(prv_call_a, nullptr);
  stub_pebble_tasks_set_current(PebbleTask_Main);
  main_queue_call(prv_call_b, nullptr);
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_MAIN_QUEUE), 1);

  pbl_test_assert_str_eq(prv_run_all(), "ba");
}

PBL_TEST(main_queue, interrupt_calls_go_to_the_kernel_queue) {
  s_in_isr = true;
  main_queue_call(prv_call_a, nullptr);
  pbl_test_assert(main_queue_try_call(prv_call_b, nullptr));
  s_in_isr = false;
  pbl_test_assert_eq(pbl_msgq_num_used(KERNEL_QUEUE), 2);
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_MAIN_QUEUE), 0);
  pbl_test_assert_str_eq(prv_run_all(), "ab");
}

PBL_TEST(main_queue, kernel_queue_before_processes) {
  main_queue_call_after_process(PebbleTask_App, prv_call_a, nullptr);
  main_queue_call_after_process(PebbleTask_Worker, prv_call_c, nullptr);
  s_in_isr = true;
  main_queue_call(prv_call_d, nullptr);
  main_queue_call(prv_call_b, nullptr);
  s_in_isr = false;

  pbl_test_assert_str_eq(prv_run_all(), "dbac");
}

PBL_TEST(main_queue, activated_queue_served_first) {
  main_queue_call_after_process(PebbleTask_App, prv_call_a, nullptr);
  main_queue_call_after_process(PebbleTask_Worker, prv_call_c, nullptr);

  s_forced_activation = FROM_WORKER_QUEUE;
  // The worker queue is empty after the first: fall back to the app's.
  pbl_test_assert_str_eq(prv_run_all(), "ca");

  // An empty activated kernel queue yields nothing.
  s_forced_activation = KERNEL_QUEUE;
  pbl_test_assert(!main_queue_run_one());

  main_queue_call_after_process(PebbleTask_Worker, prv_call_c, nullptr);
  pbl_test_assert_str_eq(prv_run_all(), "c");
}

PBL_TEST(main_queue, try_call_fails_on_full_queue) {
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  int num_calls = 0;
  while (main_queue_try_call(prv_call_a, nullptr)) {
    num_calls++;
  }
  pbl_test_assert_eq(num_calls, 32);
  pbl_test_assert_eq(s_num_resets, 0);

  // From Main, its own queue
  stub_pebble_tasks_set_current(PebbleTask_Main);
  pbl_test_assert(main_queue_try_call(prv_call_b, nullptr));
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_MAIN_QUEUE), 1);
}

PBL_TEST(main_queue, full_kernel_queue_resets) {
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  for (int i = 0; i < 32; i++) {
    main_queue_call(prv_call_a, nullptr);
  }
  pbl_test_assert_panic(main_queue_call(prv_call_b, nullptr));
  pbl_test_assert_eq(s_num_resets, 1);
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_EventQueueFull);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event, (uint32_t)(uintptr_t)prv_call_b);
  pbl_test_assert_eq(s_reboot_reason.event_queue.current_event, 0);

  s_in_isr = true;
  pbl_test_assert_panic(main_queue_call(prv_call_c, nullptr));
  s_in_isr = false;
  pbl_test_assert_eq(s_num_resets, 2);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event, (uint32_t)(uintptr_t)prv_call_c);
}

// Queues more calls to Main than its own queue holds.
static void prv_flood_from_main(void *data) {
  for (int i = 0; i < 15; i++) {
    main_queue_call(prv_call_a, nullptr);
  }
}

PBL_TEST(main_queue, full_main_queue_resets_with_the_current_call) {
  main_queue_call(prv_flood_from_main, nullptr);
  pbl_test_assert_panic(main_queue_run_one());
  pbl_test_assert_eq(s_num_resets, 1);
  pbl_test_assert_eq(s_reboot_reason.event_queue.current_event,
                     (uint32_t)(uintptr_t)prv_flood_from_main);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event, (uint32_t)(uintptr_t)prv_call_a);
}

PBL_TEST(main_queue, full_process_queue_resets) {
  for (int i = 0; i < 10; i++) {
    main_queue_call_after_process(PebbleTask_App, prv_call_a, nullptr);
  }
  pbl_test_assert_panic(main_queue_call_after_process(PebbleTask_App, prv_call_b, nullptr));
  pbl_test_assert_eq(s_num_resets, 1);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event, (uint32_t)(uintptr_t)prv_call_b);

  pbl_test_assert_panic(main_queue_call_after_process(PebbleTask_Main, prv_call_a, nullptr));
}

PBL_TEST(main_queue, call_from_process) {
  int data;
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  main_queue_call_from_process(prv_call_a, &data);
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_WORKER_QUEUE), 1);
  stub_pebble_tasks_set_current(PebbleTask_Main);
  pbl_test_assert_str_eq(prv_run_all(), "a");
  pbl_test_assert_ptr_eq(s_last_data, &data);

  // A process whose queue stays full is killed
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  for (int i = 0; i < 5; i++) {
    main_queue_call_from_process(prv_call_a, nullptr);
  }
  pbl_test_assert_eq(s_num_syscall_fails, 0);
  pbl_test_assert_panic(main_queue_call_from_process(prv_call_a, nullptr));
  pbl_test_assert_eq(s_num_syscall_fails, 1);
  pbl_test_assert_eq(s_num_resets, 0);
}

PBL_TEST(main_queue, reset_process) {
  main_queue_call_after_process(PebbleTask_App, prv_call_a, nullptr);
  main_queue_call_after_process(PebbleTask_App, prv_call_a, nullptr);
  main_queue_call_after_process(PebbleTask_Worker, prv_call_c, nullptr);

  main_queue_reset_process(PebbleTask_App);
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_APP_QUEUE), 0);
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_WORKER_QUEUE), 1);

  main_queue_reset_process(PebbleTask_Worker);
  pbl_test_assert_eq(pbl_msgq_num_used(FROM_WORKER_QUEUE), 0);
  pbl_test_assert_str_eq(prv_run_all(), "");

  pbl_test_assert_panic(main_queue_reset_process(PebbleTask_Main));
}
