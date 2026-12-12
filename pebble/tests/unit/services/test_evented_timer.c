/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_pbl_malloc.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/core/events.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/evented_timer.h>

// Fakes
///////////////////////////////////////////////////////////
static PebbleTask s_current_task;

PebbleTask pebble_task_get_current(void) {
  return s_current_task;
}

const char *pebble_task_get_name(PebbleTask task) {
  return "App <Stub>";
}

static PebbleEvent s_last_event;
static EventedTimerID s_cancel_while_posting;

bool process_manager_send_event_to_process(PebbleTask task, PebbleEvent *e) {
  s_last_event = *e;
  if (s_cancel_while_posting != EVENTED_TIMER_INVALID_ID) {
    evented_timer_cancel(s_cancel_while_posting);
  }
  return true;
}

// The queue, for what the service submits directly.
#define MAX_SUBMITTED 256

static struct pbl_work *s_submitted[MAX_SUBMITTED];
static size_t s_num_submitted;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  pbl_test_assert(q == &pbl_sys_workq_high);
  pbl_test_assert(s_num_submitted < MAX_SUBMITTED);
  s_submitted[s_num_submitted++] = work;
  return true;
}

static void prv_run_submitted(void) {
  for (size_t i = 0; i < s_num_submitted; i++) {
    s_submitted[i]->fn(s_submitted[i]);
  }
  s_num_submitted = 0;
}

// Tests
///////////////////////////////////////////////////////////
int s_times_callback_executed = 0;

static void stub_evented_timer_callback(void *data) {
  s_times_callback_executed++;
  s_last_event = (PebbleEvent){};
}

static void prv_run_event(void) {
  s_last_event.callback.callback(s_last_event.callback.data);
}

PBL_TEST_SETUP(evented_timer) {
  s_current_task = PebbleTask_App;
  s_times_callback_executed = 0;
  s_cancel_while_posting = EVENTED_TIMER_INVALID_ID;
  s_num_submitted = 0;

  s_last_event = (PebbleEvent){};
}

PBL_TEST_TEARDOWN(evented_timer) {
  s_cancel_while_posting = EVENTED_TIMER_INVALID_ID;
  evented_timer_clear_process_timers(PebbleTask_App);
  evented_timer_clear_process_timers(PebbleTask_Worker);
  prv_run_submitted();
  fake_pbl_malloc_check_net_allocs();
  evented_timer_reset();
  fake_work_cleanup();
  fake_pbl_malloc_clear_tracking();
}

PBL_TEST(evented_timer, simple) {
  EventedTimerID e_timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);

  pbl_test_assert(e_timer != EVENTED_TIMER_INVALID_ID);
  struct pbl_delayed_work *dwork = fake_work_get_next();
  pbl_test_assert(fake_work_is_scheduled(dwork));
  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
  pbl_test_assert(!s_times_callback_executed);

  // Fire the timer on "the timer task"
  fake_work_fire(dwork);

  // We know have an event to run on "the app task"
  pbl_test_assert_eq(s_last_event.type, PEBBLE_CALLBACK_EVENT);
  pbl_test_assert(!s_times_callback_executed);

  // Run the code on "the app task"
  prv_run_event();

  // And we're done!
  pbl_test_assert(s_times_callback_executed == 1);

  // Nothing is left to fire (not a repeating timer)
  pbl_test_assert(fake_work_get_next() == nullptr);
  pbl_test_assert(!evented_timer_exists(e_timer));
  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
}

PBL_TEST(evented_timer, repeating) {
  EventedTimerID e_timer = evented_timer_register(100, true, stub_evented_timer_callback, 0);

  struct pbl_delayed_work *dwork = fake_work_get_next();
  pbl_test_assert(fake_work_is_scheduled(dwork));
  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
  pbl_test_assert(!s_times_callback_executed);

  for (int i = 0; i < 10; ++i) {
    // Fire the timer on "the timer task"
    fake_work_fire(dwork);

    // It is armed again for the same period
    pbl_test_assert(fake_work_is_scheduled(dwork));
    pbl_test_assert_eq(fake_work_timeout_ms(dwork), 100);

    // We know have an event to run on "the app task"
    pbl_test_assert_eq(s_last_event.type, PEBBLE_CALLBACK_EVENT);
    pbl_test_assert(s_times_callback_executed == i);

    // Run the code on "the app task"
    prv_run_event();

    // And we're done!
    pbl_test_assert(s_times_callback_executed == i + 1);
    pbl_test_assert(evented_timer_exists(e_timer));
  }
}

PBL_TEST(evented_timer, repeating_keeps_rescheduled_period) {
  EventedTimerID e_timer = evented_timer_register(100, true, stub_evented_timer_callback, 0);
  struct pbl_delayed_work *dwork = fake_work_get_next();

  pbl_test_assert(evented_timer_reschedule(e_timer, 300));
  pbl_test_assert_eq(fake_work_timeout_ms(dwork), 300);

  fake_work_fire(dwork);
  pbl_test_assert_eq(fake_work_timeout_ms(dwork), 300);
}

PBL_TEST(evented_timer, repeating_rescheduled_while_running) {
  EventedTimerID e_timer = evented_timer_register(100, true, stub_evented_timer_callback, 0);
  struct pbl_delayed_work *dwork = fake_work_get_next();

  // The run is dequeued, then the reschedule gets the mutex first: the new delay stands.
  fake_work_set_running(dwork);
  pbl_test_assert(evented_timer_reschedule(e_timer, 300));
  dwork->work.fn(&dwork->work);

  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
  pbl_test_assert(fake_work_is_scheduled(dwork));
  pbl_test_assert_eq(fake_work_timeout_ms(dwork), 300);
}

PBL_TEST(evented_timer, cancel_stops_repeating_while_posting) {
  EventedTimerID e_timer = evented_timer_register(100, true, stub_evented_timer_callback, 0);
  struct pbl_delayed_work *dwork = fake_work_get_next();

  s_cancel_while_posting = e_timer;
  fake_work_fire(dwork);

  // The run must not arm the timer again, and it is still allocated until this point.
  pbl_test_assert(fake_work_get_next() == nullptr);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 1);
  prv_run_submitted();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);

  // The event it posted finds no timer.
  prv_run_event();
  pbl_test_assert(!s_times_callback_executed);
}

PBL_TEST(evented_timer, reschedule) {
  EventedTimerID timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);
  struct pbl_delayed_work *dwork = fake_work_get_next();

  pbl_test_assert(evented_timer_reschedule(timer, 200));
  pbl_test_assert_eq(fake_work_timeout_ms(dwork), 200);

  // Too late once it fired, even if the event did not reach the app yet.
  fake_work_fire(dwork);
  pbl_test_assert(!evented_timer_reschedule(timer, 200));
  pbl_test_assert(!fake_work_is_scheduled(dwork));

  prv_run_event();
  pbl_test_assert_eq(s_times_callback_executed, 1);
  pbl_test_assert(!evented_timer_reschedule(timer, 200));
}

PBL_TEST(evented_timer, reschedule_one_shot_while_running) {
  EventedTimerID timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);
  struct pbl_delayed_work *dwork = fake_work_get_next();

  fake_work_set_running(dwork);
  pbl_test_assert(!evented_timer_reschedule(timer, 200));
  fake_work_cleanup();
}

PBL_TEST(evented_timer, huge_timeout_is_not_forever) {
  evented_timer_register(UINT32_MAX, false, stub_evented_timer_callback, 0);

  const uint64_t expected = ((uint64_t)UINT32_MAX * PBL_TICK_HZ) / 1000U;
  pbl_test_assert_eq(fake_work_get_next()->timer.timeout.expires,
                     expected < PBL_TICK_FOREVER ? expected : PBL_TICK_FOREVER - 1U);
}

PBL_TEST(evented_timer, cancel_during_work) {
  EventedTimerID timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);

  // We've started the timer, but it hasn't fired yet.
  struct pbl_delayed_work *dwork = fake_work_get_next();
  pbl_test_assert(fake_work_is_scheduled(dwork));
  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
  pbl_test_assert(!s_times_callback_executed);

  // A run was dequeued and waits for the mutex, which the cancel has. The cancel must not wait for
  // the run, and must leave it something valid to read.
  pbl_work_fn_t stale_run = dwork->work.fn;
  fake_work_set_running(dwork);
  evented_timer_cancel(timer);
  pbl_test_assert(!evented_timer_exists(timer));
  pbl_test_assert(!fake_work_is_scheduled(dwork));
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 1);

  // While that memory is still taken, a new timer cannot have the address of the old one.
  EventedTimerID new_timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);
  pbl_test_assert(new_timer != timer);
  struct pbl_delayed_work *new_dwork = fake_work_get_next();
  pbl_test_assert(new_dwork != dwork);

  // The stale run generates no event and leaves the new timer alone.
  stale_run(&dwork->work);
  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
  pbl_test_assert(!s_times_callback_executed);
  pbl_test_assert(fake_work_is_scheduled(new_dwork));

  // The queue gets to the old timer after the run, and that frees it.
  prv_run_submitted();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 1);
  fake_work_cleanup();
}

PBL_TEST(evented_timer, cancel_during_app_event) {
  EventedTimerID timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);

  // We've started the timer, but it hasn't fired yet.
  struct pbl_delayed_work *dwork = fake_work_get_next();
  pbl_test_assert(fake_work_is_scheduled(dwork));
  pbl_test_assert_eq(s_last_event.type, PEBBLE_NULL_EVENT);
  pbl_test_assert(!s_times_callback_executed);

  // Fire the timer on "the timer task"
  fake_work_fire(dwork);

  // We know have an event to run on "the app task"
  pbl_test_assert_eq(s_last_event.type, PEBBLE_CALLBACK_EVENT);
  pbl_test_assert(!s_times_callback_executed);

  // Now cancel the timer after the event has been run on the timer task but before it's handled on
  // the app task
  evented_timer_cancel(timer);

  // Run the code on "the app task"
  prv_run_event();

  // And we're done! Even though we let the timer fire and generate the event, cancelling before the
  // event is handled should stop the registered timer callback from being called.
  pbl_test_assert(!s_times_callback_executed);
}

PBL_TEST(evented_timer, stale_id_never_matches) {
  EventedTimerID old_timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);
  evented_timer_cancel(old_timer);
  prv_run_submitted();

  // Even at the same address, as the fake's heap may hand out the same block.
  for (int i = 0; i < 100; i++) {
    EventedTimerID timer = evented_timer_register(100, false, stub_evented_timer_callback, 0);
    pbl_test_assert(timer != EVENTED_TIMER_INVALID_ID);
    pbl_test_assert(timer != old_timer);
    pbl_test_assert(!evented_timer_exists(old_timer));
    evented_timer_cancel(old_timer);
    pbl_test_assert(evented_timer_exists(timer));
    evented_timer_cancel(timer);
    prv_run_submitted();
    old_timer = timer;
  }
}

PBL_TEST(evented_timer, process_out_of_memory_gets_an_error) {
  s_current_task = PebbleTask_App;
  fake_malloc_set_largest_free_block(1);
  pbl_test_assert_eq(evented_timer_register(100, false, stub_evented_timer_callback, 0),
                     EVENTED_TIMER_INVALID_ID);
  fake_malloc_set_largest_free_block(~0);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  pbl_test_assert(fake_work_get_next() == nullptr);
}

PBL_TEST(evented_timer, max_per_process) {
  // Fired timers are still counted until their event is consumed.
  for (int i = 0; i < CONFIG_SERVICE_EVENTED_TIMER_MAX_PER_PROCESS; i++) {
    pbl_test_assert(evented_timer_register(100, false, stub_evented_timer_callback, 0) !=
                    EVENTED_TIMER_INVALID_ID);
    fake_work_fire(fake_work_get_next());
  }
  pbl_test_assert_eq(evented_timer_register(100, false, stub_evented_timer_callback, 0),
                     EVENTED_TIMER_INVALID_ID);

  // Another process has its own count.
  s_current_task = PebbleTask_Worker;
  pbl_test_assert(evented_timer_register(100, false, stub_evented_timer_callback, 0) !=
                  EVENTED_TIMER_INVALID_ID);
  fake_work_cleanup();
}

PBL_TEST(evented_timer, clear_process_timers) {
  EventedTimerID app_timers[20];
  EventedTimerID worker_timers[5];

  for (size_t i = 0; i < PBL_ARRAY_SIZE(app_timers); i++) {
    app_timers[i] = evented_timer_register(100, i % 2, stub_evented_timer_callback, 0);
  }
  s_current_task = PebbleTask_Worker;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(worker_timers); i++) {
    worker_timers[i] = evented_timer_register(50, false, stub_evented_timer_callback, 0);
  }

  evented_timer_clear_process_timers(PebbleTask_App);

  for (size_t i = 0; i < PBL_ARRAY_SIZE(app_timers); i++) {
    pbl_test_assert(!evented_timer_exists(app_timers[i]));
  }
  for (size_t i = 0; i < PBL_ARRAY_SIZE(worker_timers); i++) {
    pbl_test_assert(evented_timer_exists(worker_timers[i]));
  }
  // Nothing ran, so nothing had to wait.
  pbl_test_assert_eq(s_num_submitted, 0);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), PBL_ARRAY_SIZE(worker_timers));

  // Only the worker's are still armed.
  for (size_t i = 0; i < PBL_ARRAY_SIZE(worker_timers); i++) {
    fake_work_fire(fake_work_get_next());
  }
  pbl_test_assert(fake_work_get_next() == nullptr);
}
