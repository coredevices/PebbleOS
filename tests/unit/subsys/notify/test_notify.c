/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/kernel.h>
#include <pbl/kernel/work.h>
#include <pbl/notify/notify.h>

#include <kernel_test.h>
#include <pbl_test.h>

void pbl_log_sync(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
                  ...) {
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
}

struct state {
  int a;
  int b;
};

PBL_NOTIFY_CHANNEL_DEFINE(chan_state, struct state);
PBL_NOTIFY_CHANNEL_DEFINE(chan_other, int);
PBL_NOTIFY_CHANNEL_DEFINE(chan_unpublished, struct state);

#define STACK 4096
static uint8_t s_stacks[2][STACK] __attribute__((aligned(8)));
static struct pbl_thread s_threads[2];
static PBL_WORKQ_DEFINE(s_q);

static int s_state_calls;
static struct state s_state_seen;
static bool s_state_on_q;
static int s_other_calls;

static void prv_state_cb(const struct pbl_notify_channel *chan) {
  s_state_calls++;
  s_state_on_q = pbl_workq_is_current(&s_q);
  pbl_notify_read(chan, &s_state_seen);
}

static void prv_other_cb(const struct pbl_notify_channel *chan) {
  s_other_calls++;
}

PBL_NOTIFY_LISTENER_DEFINE(test_state, chan_state, prv_state_cb, &s_q);
PBL_NOTIFY_LISTENER_DEFINE(test_other, chan_other, prv_other_cb, &s_q);

static void prv_spawn(int i, const char *name, void (*entry)(void *), void *arg, pbl_prio_t prio) {
  struct pbl_thread_attr attr = {
    .name = name,
    .entry = entry,
    .arg = arg,
    .prio = prio,
    .privileged = true,
    .stack = s_stacks[i],
    .stack_size = STACK,
  };
  pbl_test_assert_eq(pbl_thread_create(&s_threads[i], &attr), 0);
}

static void prv_run(void (*entry)(void *)) {
  // The queue runs below the test thread, so it only runs once the test thread blocks.
  prv_spawn(0, "q", pbl_workq_thread, &s_q, 2);
  prv_spawn(1, "test", entry, nullptr, 3);
  pbl_test_kernel_run();
}

static void prv_idle(void) {
  pbl_thread_sleep(PBL_MSEC(10));
}

PBL_TEST_SETUP(notify) {
  memset(s_threads, 0, sizeof(s_threads));
  pbl_workq_init(&s_q);
  s_state_calls = 0;
  s_state_seen = (struct state){};
  s_state_on_q = false;
  s_other_calls = 0;
}

PBL_TEST_TEARDOWN(notify) {
}

static void prv_unpublished_entry(void *arg) {
  struct state st = {.a = -1, .b = -1};
  pbl_notify_read(&chan_unpublished, &st);
  pbl_test_assert_eq(st.a, 0);
  pbl_test_assert_eq(st.b, 0);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, value_is_zero_until_published) {
  prv_run(prv_unpublished_entry);
}

static void prv_coalesce_entry(void *arg) {
  pbl_notify_publish(&chan_state, &(struct state){.a = 1, .b = 10});
  pbl_notify_publish(&chan_state, &(struct state){.a = 2, .b = 20});
  pbl_notify_publish(&chan_state, &(struct state){.a = 3, .b = 30});
  pbl_test_assert_eq(s_state_calls, 0);

  struct state st;
  pbl_notify_read(&chan_state, &st);
  pbl_test_assert_eq(st.a, 3);
  pbl_test_assert_eq(st.b, 30);

  prv_idle();
  pbl_test_assert_eq(s_state_calls, 1);
  pbl_test_assert_eq(s_state_seen.a, 3);
  pbl_test_assert_eq(s_state_seen.b, 30);
  pbl_test_assert(s_state_on_q);

  pbl_notify_publish(&chan_state, &(struct state){.a = 4});
  prv_idle();
  pbl_test_assert_eq(s_state_calls, 2);
  pbl_test_assert_eq(s_state_seen.a, 4);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, listener_runs_once_on_its_queue_with_the_latest_value) {
  prv_run(prv_coalesce_entry);
}

static void prv_channels_entry(void *arg) {
  pbl_notify_publish(&chan_other, &(int){7});
  prv_idle();
  pbl_test_assert_eq(s_other_calls, 1);
  pbl_test_assert_eq(s_state_calls, 0);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, listeners_follow_one_channel) {
  prv_run(prv_channels_entry);
}

static void prv_isr_entry(void *arg) {
  pbl_test_isr_enter();
  pbl_notify_publish(&chan_state, &(struct state){.a = 5});
  pbl_test_isr_exit();

  prv_idle();
  pbl_test_assert_eq(s_state_calls, 1);
  pbl_test_assert_eq(s_state_seen.a, 5);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, publish_from_isr) {
  prv_run(prv_isr_entry);
}
