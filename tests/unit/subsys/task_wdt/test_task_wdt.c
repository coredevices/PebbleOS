/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/watchdog.h>
#include <pbl/kernel/kernel.h>
#include <pbl/kernel/work.h>
#include <pbl/task_wdt/task_wdt.h>

#include <fff.h>
#include <kernel_test.h>
#include <pbl_test.h>

// The subsystem on the POSIX kernel: time only moves when every thread is
// blocked, so the watchdog thread's periodic sleep drives the clock.

void pbl_task_wdt_reset_for_test(void);

#define STACK 4096
static uint8_t s_stacks[4][STACK] __attribute__((aligned(8)));
static struct pbl_thread s_threads[4];

#define PERIOD_MS  CONFIG_TASK_WDT_CHECK_PERIOD_MS
#define GRACE_MS   CONFIG_TASK_WDT_GRACE_MS
#define TIMEOUT_MS 2000

// The last stall reported, until a recovery is.
static struct pbl_task_wdt_stall s_stall;
static bool s_stalled;

static int s_callbacks;
static int s_callback_channel;
static uint32_t s_first_callback_ms;
static void *s_callback_work;

static bool s_reset;
static uint32_t s_reset_ms;

static uint32_t prv_now_ms(void) {
  return pbl_ticks_to_ms(pbl_uptime_ticks());
}

// ---- stubs ------------------------------------------------------------------

void pbl_log_sync(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
                  ...) {
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
}

FAKE_VALUE_FUNC(int, pbl_watchdog_feed, const struct pbl_watchdog *);

const struct pbl_watchdog *const WATCHDOG = nullptr;

void pbl_task_wdt_stalled(const struct pbl_task_wdt_stall *stall) {
  s_stall = *stall;
  s_stalled = true;
}

void pbl_task_wdt_recovered(void) {
  s_stalled = false;
}

[[noreturn]] void pbl_task_wdt_expired(void) {
  s_reset = true;
  s_reset_ms = prv_now_ms();
  pbl_test_kernel_stop();
  abort();
}

// ---- helpers ----------------------------------------------------------------

static struct pbl_thread *prv_spawn(int i, const char *name, void (*entry)(void *), void *arg) {
  struct pbl_thread_attr attr = {
    .name = name,
    .entry = entry,
    .arg = arg,
    .prio = 2,
    .privileged = true,
    .stack = s_stacks[i],
    .stack_size = STACK,
  };
  pbl_test_assert_eq(pbl_thread_create(&s_threads[i], &attr), 0);
  return &s_threads[i];
}

static void *prv_callback(int channel_id, void *user_data) {
  if (s_callbacks++ == 0) {
    s_first_callback_ms = prv_now_ms();
    s_callback_channel = channel_id;
  }
  s_callback_work = user_data;
  return user_data;
}

static void prv_sleep_ms(uint32_t ms) {
  pbl_thread_sleep(PBL_MSEC(ms));
}

PBL_TEST_SETUP(task_wdt) {
  memset(s_threads, 0, sizeof(s_threads));
  memset(&s_stall, 0, sizeof(s_stall));
  s_stalled = false;
  RESET_FAKE(pbl_watchdog_feed);
  s_callbacks = 0;
  s_callback_channel = -1;
  s_first_callback_ms = 0;
  s_callback_work = nullptr;
  s_reset = false;
  s_reset_ms = 0;
  pbl_task_wdt_reset_for_test();
  pbl_task_wdt_init();
}

PBL_TEST_TEARDOWN(task_wdt) {
}

// ---- tests ------------------------------------------------------------------

static void prv_feeding_entry(void *arg) {
  int ch = pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr);
  pbl_test_assert(ch >= 0);
  for (int i = 0; i < 10; i++) {
    prv_sleep_ms(TIMEOUT_MS / 2);
    pbl_test_assert_eq(pbl_task_wdt_feed(ch), 0);
  }
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, fed_channel_never_expires) {
  prv_spawn(0, "fed", prv_feeding_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert_eq(s_callbacks, 0);
  pbl_test_assert(!s_reset);
  // Ten half-timeouts of feeding is 10 s: the hardware watchdog got fed
  // once per check period throughout.
  pbl_test_assert(pbl_watchdog_feed_fake.call_count >= 10 * (TIMEOUT_MS / 2) / PERIOD_MS - 1);
}

static int s_work;

static void prv_stuck_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, &s_work) >= 0);
  // Blocked forever from the kernel's point of view; only the watchdog runs.
  prv_sleep_ms(60 * 1000);
  pbl_test_fail("the stuck thread outlived the watchdog");
}

PBL_TEST(task_wdt, unfed_channel_calls_back_then_resets) {
  prv_spawn(0, "stuck", prv_stuck_entry, nullptr);
  pbl_test_kernel_run();

  pbl_test_assert(s_callbacks >= 1);
  pbl_test_assert(s_first_callback_ms >= TIMEOUT_MS);
  pbl_test_assert(s_first_callback_ms < TIMEOUT_MS + PERIOD_MS);
  pbl_test_assert_eq(s_callback_channel, 0);

  pbl_test_assert(s_reset);
  pbl_test_assert(s_reset_ms >= TIMEOUT_MS + GRACE_MS);
  pbl_test_assert(s_reset_ms < TIMEOUT_MS + GRACE_MS + PERIOD_MS);
  // The grace period runs from the first expired check, which never resets.
  pbl_test_assert_eq(s_reset_ms, s_first_callback_ms + GRACE_MS);
  pbl_test_assert_eq(s_callbacks, 2);

  pbl_test_assert(s_stalled);
  pbl_test_assert_eq(s_stall.fed_mask, 0x0);
  pbl_test_assert_eq(s_stall.active_mask, 0x1);
  pbl_test_assert_ptr_eq(s_stall.work, &s_work);
}

static void *prv_recovering_callback(int channel_id, void *user_data) {
  s_callbacks++;
  pbl_task_wdt_feed(channel_id);
  return nullptr;
}

static void prv_recovered_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_recovering_callback, nullptr) >= 0);
  prv_sleep_ms(TIMEOUT_MS + PERIOD_MS + GRACE_MS);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, callback_recovers_overdue_channel) {
  // Already more than the grace period overdue when first found expired.
  pbl_test_assert(PERIOD_MS - TIMEOUT_MS >= GRACE_MS);
  prv_spawn(0, "recovered", prv_recovered_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(!s_reset);
  pbl_test_assert_eq(s_callbacks, 1);
  pbl_test_assert(!s_stalled);
}

static void prv_late_feed_entry(void *arg) {
  int ch = pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr);
  // Expire, then recover inside the grace period.
  prv_sleep_ms(TIMEOUT_MS + PERIOD_MS / 2);
  pbl_test_assert(s_callbacks >= 1);
  pbl_test_assert(s_stalled);
  pbl_task_wdt_feed(ch);
  prv_sleep_ms(TIMEOUT_MS / 2);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, feed_inside_grace_recovers) {
  prv_spawn(0, "late", prv_late_feed_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(!s_reset);
  pbl_test_assert(!s_stalled);
}

static void prv_suspended_entry(void *arg) {
  pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr);
  pbl_task_wdt_suspend(3 * TIMEOUT_MS);
  prv_sleep_ms(2 * TIMEOUT_MS);
  pbl_test_assert_eq(s_callbacks, 0);
  // The suspension ends at 3 timeouts and the channel restarts from there.
  prv_sleep_ms(2 * TIMEOUT_MS + 2 * PERIOD_MS);
  pbl_test_assert(s_callbacks >= 1);
  pbl_test_assert(s_first_callback_ms >= 4 * TIMEOUT_MS);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, timed_suspend_defers_expiry) {
  prv_spawn(0, "suspended", prv_suspended_entry, nullptr);
  pbl_test_kernel_run();
}

static void prv_resume_entry(void *arg) {
  pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr);
  pbl_task_wdt_suspend(0);
  prv_sleep_ms(5 * TIMEOUT_MS);
  pbl_test_assert_eq(s_callbacks, 0);
  uint32_t resumed_ms = prv_now_ms();
  pbl_task_wdt_resume();
  prv_sleep_ms(TIMEOUT_MS + 2 * PERIOD_MS);
  pbl_test_assert(s_callbacks >= 1);
  pbl_test_assert(s_first_callback_ms >= resumed_ms + TIMEOUT_MS);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, resume_restarts_timeouts) {
  prv_spawn(0, "resumed", prv_resume_entry, nullptr);
  pbl_test_kernel_run();
}

static void prv_self_feeder_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr) >= 0);
  for (;;) {
    prv_sleep_ms(TIMEOUT_MS / 2);
    pbl_task_wdt_feed_self();
  }
}

static void prv_bystander_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr) >= 0);
  prv_sleep_ms(60 * 1000);
}

PBL_TEST(task_wdt, feed_self_leaves_other_channels_alone) {
  prv_spawn(0, "feeder", prv_self_feeder_entry, nullptr);
  prv_spawn(1, "bystander", prv_bystander_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(s_reset);
  pbl_test_assert_eq(s_callback_channel, 1);
  pbl_test_assert_eq(s_stall.fed_mask, 0x1);
  pbl_test_assert_eq(s_stall.active_mask, 0x3);
}

static void prv_all_feeder_entry(void *arg) {
  for (int i = 0; i < 12; i++) {
    prv_sleep_ms(TIMEOUT_MS / 2);
    pbl_task_wdt_feed_all();
  }
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, feed_all_covers_every_channel) {
  prv_spawn(0, "feeder", prv_all_feeder_entry, nullptr);
  prv_spawn(1, "bystander", prv_bystander_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(!s_reset);
  pbl_test_assert_eq(s_callbacks, 0);
}

static void prv_thread_feeder_entry(void *arg) {
  struct pbl_thread *other = arg;
  for (int i = 0; i < 12; i++) {
    prv_sleep_ms(TIMEOUT_MS / 2);
    pbl_task_wdt_feed_thread(other);
  }
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, feed_thread_feeds_on_behalf) {
  struct pbl_thread *bystander = prv_spawn(1, "bystander", prv_bystander_entry, nullptr);
  prv_spawn(0, "feeder", prv_thread_feeder_entry, bystander);
  pbl_test_kernel_run();
  pbl_test_assert(!s_reset);
  pbl_test_assert_eq(s_callbacks, 0);
}

static void prv_delete_entry(void *arg) {
  int ch = pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr);
  pbl_test_assert_eq(pbl_task_wdt_delete(ch), 0);
  pbl_test_assert_eq(pbl_task_wdt_delete(ch), -EINVAL);
  pbl_test_assert_eq(pbl_task_wdt_feed(ch), -EINVAL);
  prv_sleep_ms(3 * TIMEOUT_MS);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, deleted_channel_is_forgotten) {
  prv_spawn(0, "deleter", prv_delete_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(!s_reset);
  pbl_test_assert_eq(s_callbacks, 0);
}

static void prv_exhaust_entry(void *arg) {
  int ids[CONFIG_TASK_WDT_CHANNELS];
  for (int i = 0; i < CONFIG_TASK_WDT_CHANNELS; i++) {
    ids[i] = pbl_task_wdt_add(nullptr, TIMEOUT_MS, nullptr, nullptr);
    pbl_test_assert_eq(ids[i], i);
  }
  pbl_test_assert_eq(pbl_task_wdt_add(nullptr, TIMEOUT_MS, nullptr, nullptr), -ENOMEM);
  pbl_test_assert_eq(pbl_task_wdt_delete(ids[1]), 0);
  pbl_test_assert_eq(pbl_task_wdt_add(nullptr, TIMEOUT_MS, nullptr, nullptr), 1);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, channel_pool_is_bounded) {
  prv_spawn(0, "exhaust", prv_exhaust_entry, nullptr);
  pbl_test_kernel_run();
}

static uint32_t s_wait_end_ms;

static void prv_waiting_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr) >= 0);
  pbl_task_wdt_set_waiting(true);
  prv_sleep_ms(10 * TIMEOUT_MS);
  pbl_test_assert_eq(s_callbacks, 0);
  pbl_task_wdt_set_waiting(false);
  s_wait_end_ms = prv_now_ms();
  prv_sleep_ms(60 * 1000);
}

PBL_TEST(task_wdt, waiting_channel_does_not_expire) {
  prv_spawn(0, "waiting", prv_waiting_entry, nullptr);
  pbl_test_kernel_run();
  // Busy since the wait ended without feeding: the timeout restarted there.
  pbl_test_assert(s_callbacks >= 1);
  pbl_test_assert(s_first_callback_ms >= s_wait_end_ms + TIMEOUT_MS);
  pbl_test_assert(s_first_callback_ms < s_wait_end_ms + TIMEOUT_MS + PERIOD_MS);
  pbl_test_assert(s_reset);
}

static void prv_waiting_bystander_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr) >= 0);
  pbl_task_wdt_set_waiting(true);
  prv_sleep_ms(60 * 1000);
}

PBL_TEST(task_wdt, waiting_is_per_thread) {
  prv_spawn(0, "waiting", prv_waiting_bystander_entry, nullptr);
  prv_spawn(1, "stuck", prv_bystander_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(s_reset);
  pbl_test_assert_eq(s_callback_channel, 1);
  pbl_test_assert_eq(s_stall.fed_mask, 0x1);
}

static struct pbl_sem s_wake;
static uint32_t s_woken_ms;

static void prv_starved_waiter_entry(void *arg) {
  pbl_test_assert(pbl_task_wdt_add(nullptr, TIMEOUT_MS, prv_callback, nullptr) >= 0);
  pbl_task_wdt_set_waiting(true);
  pbl_sem_take(&s_wake, PBL_FOREVER);
  pbl_task_wdt_set_waiting(false);
  pbl_test_kernel_stop();
}

static void prv_hog_entry(void *arg) {
  prv_sleep_ms(10 * TIMEOUT_MS);
  pbl_test_assert_eq(s_callbacks, 0);
  pbl_sem_give(&s_wake);
  s_woken_ms = prv_now_ms();
  while (s_callbacks == 0 && prv_now_ms() < s_woken_ms + 10 * TIMEOUT_MS) {
    pbl_test_tick(1);
  }
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, woken_waiting_channel_expires_when_starved) {
  pbl_sem_init(&s_wake, 0, 1);
  prv_spawn(0, "waiter", prv_starved_waiter_entry, nullptr);
  struct pbl_thread *hog = prv_spawn(1, "hog", prv_hog_entry, nullptr);
  pbl_thread_prio_set(hog, 3);
  pbl_test_kernel_run();
  pbl_test_assert_eq(s_callbacks, 1);
  pbl_test_assert_eq(s_callback_channel, 0);
  pbl_test_assert(s_first_callback_ms >= s_woken_ms + TIMEOUT_MS);
  pbl_test_assert(s_first_callback_ms < s_woken_ms + TIMEOUT_MS + 2 * PERIOD_MS);
}

// ---- work queues ------------------------------------------------------------

static struct pbl_workq s_wq;

static void prv_quick_fn(struct pbl_work *work) {
}

static void prv_stuck_fn(struct pbl_work *work) {
  prv_sleep_ms(60 * 1000);
  pbl_test_fail("the stuck item outlived the watchdog");
}

static PBL_WORK_DEFINE(s_quick_work, prv_quick_fn);
static PBL_WORK_DEFINE(s_stuck_work, prv_stuck_fn);

static void prv_idle_queue_entry(void *arg) {
  prv_sleep_ms(1);
  pbl_test_assert(pbl_task_wdt_add_workq(&s_wq, TIMEOUT_MS, prv_callback, nullptr) >= 0);
  for (int i = 0; i < 6; i++) {
    pbl_work_submit(&s_wq, &s_quick_work);
    prv_sleep_ms(TIMEOUT_MS);
  }
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, idle_work_queue_never_expires) {
  pbl_workq_init(&s_wq);
  prv_spawn(0, "workq", pbl_workq_thread, &s_wq);
  prv_spawn(1, "main", prv_idle_queue_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert_eq(s_callbacks, 0);
  pbl_test_assert(!s_reset);
}

static void prv_threadless_queue_entry(void *arg) {
  pbl_test_assert_eq(pbl_task_wdt_add_workq(&s_wq, TIMEOUT_MS, prv_callback, nullptr), -EINVAL);
  pbl_test_kernel_stop();
}

PBL_TEST(task_wdt, work_queue_without_a_thread_is_refused) {
  pbl_workq_init(&s_wq);
  prv_spawn(0, "main", prv_threadless_queue_entry, nullptr);
  pbl_test_kernel_run();
}

static void prv_stuck_queue_entry(void *arg) {
  prv_sleep_ms(1);
  pbl_test_assert(pbl_task_wdt_add_workq(&s_wq, TIMEOUT_MS, prv_callback, &s_work) >= 0);
  pbl_work_submit(&s_wq, &s_stuck_work);
  prv_sleep_ms(60 * 1000);
}

PBL_TEST(task_wdt, stuck_work_item_expires) {
  pbl_workq_init(&s_wq);
  prv_spawn(0, "workq", pbl_workq_thread, &s_wq);
  prv_spawn(1, "main", prv_stuck_queue_entry, nullptr);
  pbl_test_kernel_run();
  pbl_test_assert(s_callbacks >= 1);
  pbl_test_assert(s_first_callback_ms >= TIMEOUT_MS);
  pbl_test_assert(s_reset);
}
