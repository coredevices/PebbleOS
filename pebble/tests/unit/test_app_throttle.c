/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_work.h"

#include <errno.h>

#include <pbl/kernel/thread.h>
#include <pbl/kernel/work.h>
#include <pbl/task_wdt/task_wdt.h>

#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_throttle.h>

// Stubs

struct pbl_workq pbl_sys_workq;
struct pbl_workq pbl_sys_workq_high;

static struct pbl_thread s_app_thread = {.name = "Notifications"};
static struct pbl_thread *s_app = &s_app_thread;
static pbl_prio_t s_app_prio;
static enum pbl_thread_state s_workq_state;
static void *s_current_fn;
static pbl_task_wdt_callback_t s_expired_cb;
static int s_wdt_add_ret;
static struct pbl_work *s_submitted;

struct pbl_thread *pebble_task_get_thread(PebbleTask task) {
  return (task == PebbleTask_App) ? s_app : nullptr;
}

void pbl_thread_prio_set(struct pbl_thread *t, pbl_prio_t prio) {
  pbl_test_assert(t == s_app);
  s_app_prio = prio;
}

enum pbl_thread_state pbl_thread_state(const struct pbl_thread *t) {
  return s_workq_state;
}

struct pbl_thread *pbl_workq_get_thread(const struct pbl_workq *q) {
  return (struct pbl_thread *)0x2;
}

void *pbl_sys_work_current_fn(void) {
  return s_current_fn;
}

int pbl_task_wdt_add_workq(struct pbl_workq *q, uint32_t timeout_ms, pbl_task_wdt_callback_t cb,
                           void *user_data) {
  s_expired_cb = cb;
  return s_wdt_add_ret;
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  pbl_test_assert(q == &pbl_sys_workq);
  s_submitted = work;
  return true;
}

// Helpers

static void prv_starve(void) {
  s_workq_state = PBL_THREAD_READY;
  s_expired_cb(0, nullptr);
}

static void prv_run_submitted(void) {
  struct pbl_work *work = s_submitted;

  pbl_test_assert(work != nullptr);
  s_submitted = nullptr;
  work->fn(work);
}

// Tests

PBL_TEST_SETUP(app_throttle) {
  s_app_prio = CONFIG_APP_THREAD_PRIO;
  s_workq_state = PBL_THREAD_BLOCKED;
  s_current_fn = nullptr;
  s_expired_cb = nullptr;
  s_submitted = nullptr;
  fake_work_cleanup();

  s_wdt_add_ret = 0;
  pbl_test_assert_eq(app_throttle_init(), 0);
  pbl_test_assert(s_expired_cb != nullptr);
}

PBL_TEST(app_throttle, init_returns_the_watchdog_error) {
  s_wdt_add_ret = -ENOMEM;
  pbl_test_assert_eq(app_throttle_init(), -ENOMEM);
}

PBL_TEST(app_throttle, idle_queue_is_left_alone) {
  s_expired_cb(0, nullptr);

  pbl_test_assert_eq(s_app_prio, CONFIG_APP_THREAD_PRIO);
  pbl_test_assert(s_submitted == nullptr);
}

PBL_TEST(app_throttle, app_parked_until_queue_catches_up) {
  prv_starve();
  pbl_test_assert_eq(s_app_prio, PBL_PRIO_IDLE);

  // Still behind a while later: the app stays parked.
  prv_starve();
  pbl_test_assert_eq(s_app_prio, PBL_PRIO_IDLE);

  prv_run_submitted();
  pbl_test_assert_eq(s_app_prio, CONFIG_APP_THREAD_PRIO);
  pbl_test_assert(fake_work_get_next() == nullptr);
}

PBL_TEST(app_throttle, app_released_when_queue_never_catches_up) {
  struct pbl_delayed_work *timeout;

  prv_starve();
  timeout = fake_work_get_next();
  pbl_test_assert(timeout != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(timeout), CONFIG_TASK_WDT_TIMEOUT_MS);

  fake_work_fire(timeout);
  pbl_test_assert_eq(s_app_prio, CONFIG_APP_THREAD_PRIO);
}
