/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/debug.h>
#include <pbl/kernel/section.h>
#include <pbl/kernel/thread.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <kernel/events.h>
#include <kernel/pebble_tasks.h>
#include <pbl_test.h>
#include <process_management/app_manager.h>
#include <process_management/worker_manager.h>
#include <system/die.h>
#include <system/reboot_reason.h>

DEFINE_FFF_GLOBALS;

// Not declared for unit tests, where the task assert macros are empty.
void pebble_task_assert_current(PebbleTask expected_task);
void pebble_task_assert_not_current(PebbleTask unexpected_task);

FAKE_VOID_FUNC(pbl_thread_suspend, struct pbl_thread *);

static struct pbl_thread s_threads[NumPebbleTask];
static struct pbl_thread s_idle_thread;
static struct pbl_thread s_other_thread;
static struct pbl_thread *s_current_thread;

struct pbl_thread *pbl_thread_current(void) {
  return s_current_thread;
}

struct pbl_thread *pbl_thread_idle(void) {
  return &s_idle_thread;
}

void pbl_thread_stack_info(const struct pbl_thread *t, struct pbl_thread_stack_info *info) {
  *info = (struct pbl_thread_stack_info){.high_water = 100 + (t - s_threads)};
}

// Run times reported by the scheduler, per thread.
#define MAX_STATS 12
static struct pbl_thread_stats s_stats[MAX_STATS];
static size_t s_num_stats;
static uint32_t s_total_run_time;

size_t pbl_thread_stats_snapshot(struct pbl_thread_stats *out, size_t max,
                                 uint32_t *total_run_time) {
  const size_t n = (s_num_stats < max) ? s_num_stats : max;
  if (n > 0) {
    memcpy(out, s_stats, n * sizeof(*out));
  }
  if (total_run_time) {
    *total_run_time = s_total_run_time;
  }
  return n;
}

static void prv_set_run_time(struct pbl_thread *thread, uint32_t run_time) {
  for (size_t i = 0; i < s_num_stats; i++) {
    if (s_stats[i].thread == thread) {
      s_stats[i].run_time = run_time;
      return;
    }
  }
  pbl_test_assert_lt(s_num_stats, MAX_STATS);
  s_stats[s_num_stats++] = (struct pbl_thread_stats){.thread = thread, .run_time = run_time};
}

static uint32_t s_metrics[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_set_unsigned(enum pbl_analytics_key key, uint32_t value) {
  s_metrics[key] = value;
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);

static void prv_collect(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, collector) {
    collector->collect();
  }
}

static RebootReason s_reboot_reason;
static int s_num_resets;
static int s_num_fatal_errors;

void reboot_reason_set(RebootReason *reason) {
  s_reboot_reason = *reason;
}

[[noreturn]] void reset_due_to_software_failure(void) {
  s_num_resets++;
  pbl_test_panic();
  pbl_test_fail("unexpected reset");
  abort();
}

[[noreturn]] void pbl_fatal_error_handler(uintptr_t lr) {
  s_num_fatal_errors++;
  pbl_test_panic();
  pbl_test_fail("unexpected fatal error");
  abort();
}

static ProcessContext s_app_context;
static ProcessContext s_worker_context;

ProcessContext *app_manager_get_task_context(void) {
  return &s_app_context;
}

ProcessContext *worker_manager_get_task_context(void) {
  return &s_worker_context;
}

static struct pbl_msgq s_kernel_main_queue;
static struct pbl_msgq s_kernel_queue;

struct pbl_msgq *event_get_to_kernel_queue(PebbleTask task) {
  return (task == PebbleTask_KernelMain) ? &s_kernel_main_queue : &s_kernel_queue;
}

static void prv_register_all(void) {
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    pebble_task_register(task, &s_threads[task]);
  }
}

PBL_TEST_SETUP(pebble_tasks) {
  RESET_FAKE(pbl_thread_suspend);
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    pebble_task_unregister(task);
  }
  static const char *const names[NumPebbleTask] = {
    "main", "sys", "worker", "app", "host", "ctrl", "hci", "high",
  };
  for (size_t i = 0; i < NumPebbleTask; i++) {
    s_threads[i] = (struct pbl_thread){};
    strcpy(s_threads[i].name, names[i]);
  }
  s_current_thread = nullptr;
  s_num_stats = 0;
  s_total_run_time = 0;
  memset(s_metrics, 0, sizeof(s_metrics));
  s_num_resets = 0;
  s_num_fatal_errors = 0;
  s_reboot_reason = (RebootReason){};
}

PBL_TEST(pebble_tasks, register_and_lookup) {
  pbl_test_assert_eq(pebble_task_get_current(), PebbleTask_Unknown);
  pbl_test_assert_ptr_eq(pebble_task_get_thread(PebbleTask_App), nullptr);
  pbl_test_assert_str_eq(pebble_task_get_name(PebbleTask_App), "Unknown");

  prv_register_all();
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    pbl_test_assert_ptr_eq(pebble_task_get_thread(task), &s_threads[task]);
    pbl_test_assert_eq(pebble_task_get_task_for_thread(&s_threads[task]), task);
  }
  pbl_test_assert_str_eq(pebble_task_get_name(PebbleTask_App), "app");
  pbl_test_assert_eq(pebble_task_get_task_for_thread(&s_other_thread), PebbleTask_Unknown);
  pbl_test_assert_eq(pebble_task_get_task_for_thread(nullptr), PebbleTask_Unknown);

  s_current_thread = &s_threads[PebbleTask_Worker];
  pbl_test_assert_eq(pebble_task_get_current(), PebbleTask_Worker);
  s_current_thread = &s_other_thread;
  pbl_test_assert_eq(pebble_task_get_current(), PebbleTask_Unknown);

  pebble_task_unregister(PebbleTask_Worker);
  pbl_test_assert_ptr_eq(pebble_task_get_thread(PebbleTask_Worker), nullptr);
  // Unregistering twice is fine.
  pebble_task_unregister(PebbleTask_Worker);
}

PBL_TEST(pebble_tasks, names) {
  pbl_test_assert_str_eq(pebble_task_get_name(PebbleTask_Unknown), "Unknown");
  pbl_test_assert_panic(pebble_task_get_name(NumPebbleTask));
}

PBL_TEST(pebble_tasks, chars) {
  const char expected[] = {
    [PebbleTask_KernelMain] = 'm', [PebbleTask_SysWorkq] = 's',     [PebbleTask_Worker] = 'w',
    [PebbleTask_App] = 'a',        [PebbleTask_BTHost] = 'b',       [PebbleTask_BTController] = 'c',
    [PebbleTask_BTHCI] = 'd',      [PebbleTask_SysWorkqHigh] = 't',
  };
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    pbl_test_assert_eq(pebble_task_get_char(task), expected[task]);
  }
  pbl_test_assert_eq(pebble_task_get_char(NumPebbleTask), '?');
  pbl_test_assert_eq(pebble_task_get_char(PebbleTask_Unknown), '?');
}

PBL_TEST(pebble_tasks, suspend) {
  prv_register_all();
  pebble_task_suspend(PebbleTask_App);
  pbl_test_assert_ptr_eq(pbl_thread_suspend_fake.arg0_val, &s_threads[PebbleTask_App]);
  pbl_test_assert_panic(pebble_task_suspend(NumPebbleTask));
}

PBL_TEST(pebble_tasks, to_queue) {
  struct pbl_msgq app_queue, worker_queue;
  s_app_context.to_process_event_queue = &app_queue;
  s_worker_context.to_process_event_queue = &worker_queue;

  prv_register_all();
  s_current_thread = &s_threads[PebbleTask_KernelMain];
  pbl_test_assert_ptr_eq(pebble_task_get_to_queue(PebbleTask_KernelMain), &s_kernel_main_queue);
  s_current_thread = &s_threads[PebbleTask_SysWorkq];
  pbl_test_assert_ptr_eq(pebble_task_get_to_queue(PebbleTask_KernelMain), &s_kernel_queue);
  pbl_test_assert_ptr_eq(pebble_task_get_to_queue(PebbleTask_App), &app_queue);
  pbl_test_assert_ptr_eq(pebble_task_get_to_queue(PebbleTask_Worker), &worker_queue);
  pbl_test_assert_ptr_eq(pebble_task_get_to_queue(PebbleTask_SysWorkq), nullptr);
  pbl_test_assert_panic(pebble_task_get_to_queue(PebbleTask_BTHost));
}

PBL_TEST(pebble_tasks, stack_overflow) {
  prv_register_all();

  // App and worker overflows are caught by the MPU instead.
  pbl_thread_stack_overflow(&s_threads[PebbleTask_App], "app");
  pbl_thread_stack_overflow(&s_threads[PebbleTask_Worker], "worker");
  pbl_test_assert_eq(s_num_resets, 0);

  pbl_test_assert_panic(pbl_thread_stack_overflow(&s_threads[PebbleTask_BTHost], "host"));
  pbl_test_assert_eq(s_num_resets, 1);
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_StackOverflow);
  pbl_test_assert_eq(s_reboot_reason.data8[0], PebbleTask_BTHost);
}

PBL_TEST(pebble_tasks, assert_current) {
  prv_register_all();
  s_current_thread = &s_threads[PebbleTask_App];

  pebble_task_assert_current(PebbleTask_App);
  pebble_task_assert_not_current(PebbleTask_Worker);
  pbl_test_assert_eq(s_num_fatal_errors, 0);

  pbl_test_assert_panic(pebble_task_assert_current(PebbleTask_Worker));
  pbl_test_assert_eq(s_num_fatal_errors, 1);
  pbl_test_assert_panic(pebble_task_assert_not_current(PebbleTask_App));
  pbl_test_assert_eq(s_num_fatal_errors, 2);
}

PBL_TEST(pebble_tasks, stack_free) {
  pebble_task_register(PebbleTask_KernelMain, &s_threads[PebbleTask_KernelMain]);
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(stack_free_kernel_main_bytes)], 100);
  // Missing tasks report the most.
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(stack_free_kernel_background_bytes)], 0xffff);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(stack_free_app_syscall_bytes)], 0xffff);
}

PBL_TEST(pebble_tasks, cpu_usage) {
  prv_register_all();

  // Start from a known baseline: the collector keeps the previous counts.
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    prv_set_run_time(&s_threads[task], 0);
  }
  prv_set_run_time(&s_idle_thread, 0);
  prv_set_run_time(&s_other_thread, 0);
  prv_collect();

  s_total_run_time += 1000;
  prv_set_run_time(&s_threads[PebbleTask_App], 250);
  prv_set_run_time(&s_threads[PebbleTask_KernelMain], 100);
  prv_set_run_time(&s_idle_thread, 600);
  prv_set_run_time(&s_other_thread, 50);
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_app_pct)], 2500);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_kernel_main_pct)], 1000);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_worker_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_idle_pct)], 6000);

  // The cycles of an app that exited still count.
  s_total_run_time += 1000;
  prv_set_run_time(&s_threads[PebbleTask_App], 750);
  pebble_task_unregister(PebbleTask_App);
  prv_set_run_time(&s_threads[PebbleTask_App], 0);
  prv_set_run_time(&s_idle_thread, 1100);
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_app_pct)], 5000);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_kernel_main_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_idle_pct)], 5000);

  // No time passed: no percentages.
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_app_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(task_cpu_idle_pct)], 0);
}
