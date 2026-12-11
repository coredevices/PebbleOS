/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/kernel.h>
#include <pbl/kernel/work.h>
#include <pbl/wire/wire.h>

#include <kernel_test.h>
#include <pbl_test.h>

void pbl_log_sync(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
                  ...) {
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
}

#define STACK 4096
static uint8_t s_stacks[2][STACK] __attribute__((aligned(8)));
static struct pbl_thread s_threads[2];
static PBL_WORKQ_DEFINE(s_q);
static PBL_WORK_POOL_DEFINE(s_pool, 8);

PBL_WIRE_WORKQ_DOMAIN_DEFINE(test_domain, &s_q, &s_pool);

static void prv_changed(const struct pbl_wire_domain *domain, bool subscribed);

PBL_WIRE_CHANNEL_DEFINE(chan_a);
PBL_WIRE_CHANNEL_DEFINE(chan_b);
PBL_WIRE_CHANNEL_DEFINE_TRACKED(chan_tracked, prv_changed, &s_q);

#define MAX_SEEN 16
static struct {
  int id;
  uintptr_t data;
  bool on_q;
} s_seen[MAX_SEEN];
static int s_num_seen;

static int s_num_changed;
static const struct pbl_wire_domain *s_changed_domain;
static bool s_changed_subscribed;

static void prv_changed(const struct pbl_wire_domain *domain, bool subscribed) {
  s_num_changed++;
  s_changed_domain = domain;
  s_changed_subscribed = subscribed;
}

static void prv_record(void *data, void *context) {
  pbl_test_assert(s_num_seen < MAX_SEEN);
  s_seen[s_num_seen].id = (int)(uintptr_t)context;
  s_seen[s_num_seen].data = (uintptr_t)data;
  s_seen[s_num_seen].on_q = pbl_workq_is_current(&s_q);
  s_num_seen++;
}

PBL_WIRE_SUBSCRIBER_DEFINE(test_static, chan_b, prv_record, (void *)100, test_domain);

static struct pbl_wire_subscriber s_sub1 = {
  .chan = &chan_a, .fn = prv_record, .context = (void *)1
};
static struct pbl_wire_subscriber s_sub2 = {
  .chan = &chan_a, .fn = prv_record, .context = (void *)2
};
static struct pbl_wire_subscriber s_tracked = {
  .chan = &chan_tracked,
  .fn = prv_record,
  .context = (void *)3,
};

//! Unsubscribes its context, then records
static void prv_remove_and_record(void *data, void *context) {
  pbl_wire_unsubscribe(context);
  prv_record(data, (void *)10);
}

//! Subscribes its context, then records
static void prv_add_and_record(void *data, void *context) {
  pbl_wire_subscribe(context);
  prv_record(data, (void *)11);
}

static struct pbl_wire_subscriber s_sub3 = {
  .chan = &chan_a, .fn = prv_record, .context = (void *)3
};
static struct pbl_wire_subscriber s_remover = {.chan = &chan_a, .fn = prv_remove_and_record};
static struct pbl_wire_subscriber s_adder = {.chan = &chan_a, .fn = prv_add_and_record};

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
  // The queue runs below the test thread, so it only runs once the test thread
  // blocks.
  prv_spawn(0, "q", pbl_workq_thread, &s_q, 2);
  prv_spawn(1, "test", entry, nullptr, 3);
  pbl_test_kernel_run();
}

static void prv_idle(void) {
  pbl_thread_sleep(PBL_MSEC(10));
}

//! Runs @p fn on the queue, in the test domain, and waits for it.
static void prv_on_q(pbl_work_call_fn_t fn, void *data) {
  pbl_test_assert_eq(pbl_work_call(&s_q, &s_pool, fn, data, PBL_NO_WAIT), 0);
  prv_idle();
}

static void prv_add(void *subscriber) {
  pbl_wire_subscribe(subscriber);
}

static void prv_remove(void *subscriber) {
  pbl_wire_unsubscribe(subscriber);
}

PBL_TEST_SETUP(wire) {
  memset(s_threads, 0, sizeof(s_threads));
  pbl_workq_init(&s_q);
  pbl_wire_domain_clear(&test_domain);
  chan_tracked.reported = 0;
  memset(s_seen, 0, sizeof(s_seen));
  s_num_seen = 0;
  s_num_changed = 0;
  s_changed_domain = nullptr;
  s_changed_subscribed = false;
}

PBL_TEST_TEARDOWN(wire) {
}

static void prv_static_entry(void *arg) {
  pbl_wire_publish(&chan_b, (void *)7);
  pbl_wire_publish(&chan_b, (void *)8);
  pbl_test_assert_eq(s_num_seen, 0);

  prv_idle();
  pbl_test_assert_eq(s_num_seen, 2);
  pbl_test_assert_eq(s_seen[0].id, 100);
  pbl_test_assert_eq(s_seen[0].data, 7);
  pbl_test_assert(s_seen[0].on_q);
  pbl_test_assert_eq(s_seen[1].data, 8);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, static_subscriber_gets_every_datum_in_its_domain) {
  prv_run(prv_static_entry);
}

static void prv_runtime_entry(void *arg) {
  prv_on_q(prv_add, &s_sub1);
  prv_on_q(prv_add, &s_sub2);
  prv_on_q(prv_add, &s_sub1);

  pbl_wire_publish(&chan_a, (void *)5);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 2);
  pbl_test_assert_eq(s_seen[0].id, 1);
  pbl_test_assert_eq(s_seen[1].id, 2);
  pbl_test_assert(s_seen[1].on_q);

  // Subscribers follow one channel
  pbl_wire_publish(&chan_b, (void *)6);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 3);
  pbl_test_assert_eq(s_seen[2].id, 100);

  prv_on_q(prv_remove, &s_sub1);
  pbl_wire_publish(&chan_a, (void *)9);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 4);
  pbl_test_assert_eq(s_seen[3].id, 2);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, runtime_subscribers_run_once_each_in_the_order_added) {
  prv_run(prv_runtime_entry);
}

static void prv_tracked_entry(void *arg) {
  prv_on_q(prv_add, &s_tracked);
  pbl_test_assert_eq(s_num_changed, 1);
  pbl_test_assert_ptr_eq(s_changed_domain, &test_domain);
  pbl_test_assert(s_changed_subscribed);

  prv_on_q(prv_remove, &s_tracked);
  pbl_test_assert_eq(s_num_changed, 2);
  pbl_test_assert(!s_changed_subscribed);

  prv_on_q(prv_add, &s_tracked);
  pbl_test_assert_eq(s_num_changed, 3);
  pbl_wire_domain_clear(&test_domain);
  prv_idle();
  pbl_test_assert_eq(s_num_changed, 4);
  pbl_test_assert(!s_changed_subscribed);

  pbl_wire_publish(&chan_tracked, (void *)1);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 0);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, owner_learns_when_domains_subscribe) {
  prv_run(prv_tracked_entry);
}

static void prv_isr_entry(void *arg) {
  pbl_test_isr_enter();
  pbl_wire_publish(&chan_b, (void *)11);
  pbl_test_isr_exit();

  prv_idle();
  pbl_test_assert_eq(s_num_seen, 1);
  pbl_test_assert_eq(s_seen[0].data, 11);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, publish_from_isr) {
  prv_run(prv_isr_entry);
}

static void prv_remove_next_entry(void *arg) {
  // The subscriber after the one running goes away, as does the running one
  s_remover.context = &s_sub2;
  prv_on_q(prv_add, &s_sub1);
  prv_on_q(prv_add, &s_remover);
  prv_on_q(prv_add, &s_sub2);
  prv_on_q(prv_add, &s_sub3);

  pbl_wire_publish(&chan_a, (void *)1);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 3);
  pbl_test_assert_eq(s_seen[0].id, 1);
  pbl_test_assert_eq(s_seen[1].id, 10);
  pbl_test_assert_eq(s_seen[2].id, 3);

  s_remover.context = &s_remover;
  pbl_wire_publish(&chan_a, (void *)2);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 6);
  pbl_test_assert_eq(s_seen[4].id, 10);
  pbl_test_assert_eq(s_seen[5].id, 3);

  pbl_wire_publish(&chan_a, (void *)3);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 8);
  pbl_test_assert_eq(s_seen[6].id, 1);
  pbl_test_assert_eq(s_seen[7].id, 3);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, unsubscribing_from_a_function_skips_only_the_removed) {
  prv_run(prv_remove_next_entry);
}

static void prv_add_in_function_entry(void *arg) {
  s_adder.context = &s_sub1;
  prv_on_q(prv_add, &s_adder);

  pbl_wire_publish(&chan_a, (void *)1);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 1);
  pbl_test_assert_eq(s_seen[0].id, 11);

  pbl_wire_publish(&chan_a, (void *)2);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 3);
  pbl_test_assert_eq(s_seen[1].id, 11);
  pbl_test_assert_eq(s_seen[2].id, 1);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, subscribing_from_a_function_waits_for_the_next_notification) {
  prv_run(prv_add_in_function_entry);
}

static void prv_except_entry(void *arg) {
  prv_on_q(prv_add, &s_sub1);

  pbl_wire_publish_except(&chan_a, &test_domain, (void *)1);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 0);

  pbl_wire_publish_except(&chan_a, &pbl_wire_sys_workq, (void *)2);
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 1);
  pbl_test_assert_eq(s_seen[0].data, 2);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, publish_leaves_a_domain_out) {
  prv_run(prv_except_entry);
}

static void prv_full_entry(void *arg) {
  prv_on_q(prv_add, &s_sub1);

  // One more than the pool of the domain holds
  for (uintptr_t i = 0; i < 9; i++) {
    pbl_wire_publish(&chan_a, (void *)i);
  }
  prv_idle();
  pbl_test_assert_eq(s_num_seen, 8);
  pbl_test_assert_eq(s_seen[7].data, 7);
  pbl_test_kernel_stop();
}

PBL_TEST(wire, full_domain_drops_the_notification) {
  prv_run(prv_full_entry);
}
