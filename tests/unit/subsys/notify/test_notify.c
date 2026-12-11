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
PBL_NOTIFY_SIGNAL_DEFINE(chan_signal);
PBL_NOTIFY_CHANNEL_DEFINE(chan_unpublished, struct state);

#define STACK 4096
static uint8_t s_stacks[2][STACK] __attribute__((aligned(8)));
static struct pbl_thread s_threads[2];
static PBL_WORKQ_DEFINE(s_q);

static int s_sync_calls;
static struct state s_sync_seen;
static bool s_sync_in_isr;
static void *s_sync_user_data;

static int s_queued_calls;
static struct state s_queued_seen;
static bool s_queued_on_q;

static int s_other_calls;
static int s_signal_calls;

static int s_dyn_calls;
static void *s_dyn_user_data;

static void prv_sync_cb(struct pbl_notify_channel *chan, void *user_data) {
  s_sync_calls++;
  s_sync_in_isr = pbl_in_isr();
  s_sync_user_data = user_data;
  pbl_notify_read(chan, &s_sync_seen);
}

static void prv_queued_cb(struct pbl_notify_channel *chan, void *user_data) {
  s_queued_calls++;
  s_queued_on_q = pbl_workq_is_current(&s_q);
  pbl_notify_read(chan, &s_queued_seen);
}

static void prv_other_cb(struct pbl_notify_channel *chan, void *user_data) {
  s_other_calls++;
}

static void prv_signal_cb(struct pbl_notify_channel *chan, void *user_data) {
  s_signal_calls++;
}

static void prv_dyn_cb(struct pbl_notify_channel *chan, void *user_data) {
  s_dyn_calls++;
  s_dyn_user_data = user_data;
}

static int s_tag;

PBL_NOTIFY_LISTENER_DEFINE(test_sync, chan_state, prv_sync_cb, &s_tag, nullptr);
PBL_NOTIFY_LISTENER_DEFINE(test_queued, chan_state, prv_queued_cb, nullptr, &s_q);
PBL_NOTIFY_LISTENER_DEFINE(test_other, chan_other, prv_other_cb, nullptr, nullptr);
PBL_NOTIFY_LISTENER_DEFINE(test_signal, chan_signal, prv_signal_cb, nullptr, &s_q);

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
  s_sync_calls = 0;
  s_sync_seen = (struct state){};
  s_sync_in_isr = false;
  s_sync_user_data = nullptr;
  s_queued_calls = 0;
  s_queued_seen = (struct state){};
  s_queued_on_q = false;
  s_other_calls = 0;
  s_signal_calls = 0;
  s_dyn_calls = 0;
  s_dyn_user_data = nullptr;
}

PBL_TEST_TEARDOWN(notify) {
}

static void prv_unpublished_entry(void *arg) {
  struct state st = {.a = -1, .b = -1};
  pbl_test_assert_eq(pbl_notify_read(&chan_unpublished, &st), 0);
  pbl_test_assert_eq(st.a, 0);
  pbl_test_assert_eq(st.b, 0);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, value_is_zero_until_published) {
  prv_run(prv_unpublished_entry);
}

static void prv_sync_entry(void *arg) {
  const uint32_t seq = pbl_notify_read(&chan_state, &(struct state){});
  pbl_notify_publish(&chan_state, &(struct state){.a = 1, .b = 2});

  pbl_test_assert_eq(s_sync_calls, 1);
  pbl_test_assert_eq(s_sync_seen.a, 1);
  pbl_test_assert_eq(s_sync_seen.b, 2);
  pbl_test_assert_ptr_eq(s_sync_user_data, &s_tag);
  pbl_test_assert(!s_sync_in_isr);

  struct state st;
  pbl_test_assert_eq(pbl_notify_read(&chan_state, &st), seq + 1);
  pbl_test_assert_eq(st.a, 1);
  pbl_test_assert_eq(st.b, 2);
  pbl_test_assert_eq(s_other_calls, 0);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, sync_listener_runs_in_publish) {
  prv_run(prv_sync_entry);
}

static void prv_coalesce_entry(void *arg) {
  pbl_notify_publish(&chan_state, &(struct state){.a = 1});
  pbl_notify_publish(&chan_state, &(struct state){.a = 2});
  pbl_notify_publish(&chan_state, &(struct state){.a = 3});
  pbl_test_assert_eq(s_queued_calls, 0);
  pbl_test_assert_eq(s_sync_calls, 3);

  prv_idle();
  pbl_test_assert_eq(s_queued_calls, 1);
  pbl_test_assert_eq(s_queued_seen.a, 3);
  pbl_test_assert(s_queued_on_q);

  pbl_notify_publish(&chan_state, &(struct state){.a = 4});
  prv_idle();
  pbl_test_assert_eq(s_queued_calls, 2);
  pbl_test_assert_eq(s_queued_seen.a, 4);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, queued_listener_coalesces_publishes) {
  prv_run(prv_coalesce_entry);
}

static void prv_channels_entry(void *arg) {
  pbl_notify_publish(&chan_other, &(int){7});
  prv_idle();
  pbl_test_assert_eq(s_other_calls, 1);
  pbl_test_assert_eq(s_sync_calls, 0);
  pbl_test_assert_eq(s_queued_calls, 0);
  pbl_test_assert_eq(s_signal_calls, 0);

  int v = 0;
  pbl_notify_read(&chan_other, &v);
  pbl_test_assert_eq(v, 7);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, listeners_follow_one_channel) {
  prv_run(prv_channels_entry);
}

static void prv_signal_entry(void *arg) {
  const uint32_t seq = pbl_notify_read(&chan_signal, nullptr);
  pbl_notify_publish(&chan_signal, nullptr);
  pbl_notify_publish(&chan_signal, nullptr);
  pbl_test_assert_eq(pbl_notify_read(&chan_signal, nullptr), seq + 2);
  prv_idle();
  pbl_test_assert_eq(s_signal_calls, 1);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, signal_has_no_value) {
  prv_run(prv_signal_entry);
}

static void prv_isr_entry(void *arg) {
  pbl_test_isr_enter();
  pbl_notify_publish(&chan_state, &(struct state){.a = 5});
  pbl_test_isr_exit();

  pbl_test_assert_eq(s_sync_calls, 1);
  pbl_test_assert(s_sync_in_isr);
  prv_idle();
  pbl_test_assert_eq(s_queued_calls, 1);
  pbl_test_assert_eq(s_queued_seen.a, 5);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, publish_from_isr) {
  prv_run(prv_isr_entry);
}

static void prv_dynamic_entry(void *arg) {
  struct pbl_notify_listener l1;
  struct pbl_notify_listener l2;
  int tag1;
  int tag2;

  pbl_notify_listener_add(&chan_other, &l1, prv_dyn_cb, &tag1, &s_q);
  pbl_notify_listener_add(&chan_other, &l2, prv_dyn_cb, &tag2, &s_q);
  pbl_notify_publish(&chan_other, &(int){1});
  prv_idle();
  pbl_test_assert_eq(s_dyn_calls, 2);
  pbl_test_assert_eq(s_other_calls, 1);

  pbl_notify_listener_remove(&l1);
  pbl_notify_publish(&chan_other, &(int){2});
  prv_idle();
  pbl_test_assert_eq(s_dyn_calls, 3);
  pbl_test_assert_ptr_eq(s_dyn_user_data, &tag2);

  // Removing a pending listener drops its call.
  pbl_notify_publish(&chan_other, &(int){3});
  pbl_notify_listener_remove(&l2);
  prv_idle();
  pbl_test_assert_eq(s_dyn_calls, 3);
  pbl_test_assert_eq(s_other_calls, 3);
  pbl_test_kernel_stop();
}

PBL_TEST(notify, runtime_listeners) {
  prv_run(prv_dynamic_entry);
}
