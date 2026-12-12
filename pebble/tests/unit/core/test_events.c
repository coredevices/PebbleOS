/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_msgq.h"
#include "fake_pebble_tasks.h"

#include <stdlib.h>

#include <pbl/kernel/malloc.h>
#include <pbl/kernel/poll.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/core/events.h>
#include <pebble/core/main_queue.h>
#include <pebble/services/app_outbox_service.h>
#include <pebble/syscall/syscall.h>
#include <pebble/system/die.h>
#include <pebble/system/reboot_reason.h>

DEFINE_FFF_GLOBALS;

FAKE_VOID_FUNC(event_service_cleanup, PebbleEvent *, PebbleTask);
FAKE_VOID_FUNC(app_outbox_service_cleanup_event, PebbleEvent *);

static RebootReason s_reboot_reason;
static int s_num_resets;

void reboot_reason_set(RebootReason *reason) {
  s_reboot_reason = *reason;
}

[[noreturn]] void reset_due_to_software_failure(void) {
  s_num_resets++;
  pbl_test_panic();
  pbl_test_fail("unexpected reset");
  abort();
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

static void prv_callback_a(void *data) {
}

static void prv_callback_b(void *data) {
}

static struct pbl_msgq *prv_kernel_queue(void) {
  return event_get_to_kernel_queue(PebbleTask_SysWorkq);
}

static PebbleEvent prv_take(void) {
  PebbleEvent e = {};
  pbl_test_assert(event_take(&e));
  return e;
}

PBL_TEST_SETUP(events) {
  FFF_RESET_HISTORY();
  RESET_FAKE(event_service_cleanup);
  RESET_FAKE(app_outbox_service_cleanup_event);
  fake_msgq_reset();
  s_num_members = 0;
  s_forced_activation = nullptr;
  s_reboot_reason = (RebootReason){};
  s_num_resets = 0;
  stub_pebble_tasks_set_current(PebbleTask_Main);
  events_init();
}

PBL_TEST_TEARDOWN(events) {
  fake_msgq_reset();
}

PBL_TEST(events, init_polls_process_and_kernel_queues) {
  pbl_test_assert_eq(s_num_members, 4);
  pbl_test_assert_ptr_eq(s_members[0], event_kernel_to_kernel_event_queue());
  pbl_test_assert_ptr_eq(s_members[1], prv_kernel_queue());
  pbl_test_assert_ptr_eq(s_members[2], event_get_to_kernel_queue(PebbleTask_App));
  pbl_test_assert_ptr_eq(s_members[3], event_get_to_kernel_queue(PebbleTask_Worker));
}

PBL_TEST(events, pending) {
  pbl_test_assert(!main_queue_pending());
  event_put(&(PebbleEvent){.type = PEBBLE_BUTTON_UP_EVENT});
  pbl_test_assert(main_queue_pending());
  PebbleEvent e;
  pbl_test_assert(event_take(&e));
  pbl_test_assert(!main_queue_pending());

  event_put_from_process(PebbleTask_Worker, &(PebbleEvent){.type = PEBBLE_PROCESS_KILL_EVENT});
  pbl_test_assert(main_queue_pending());
}

PBL_TEST(events, set_work) {
  static struct pbl_workq q;
  static struct pbl_work work;
  main_queue_set_work(&q, &work);
  pbl_test_assert_ptr_eq(s_work_q, &q);
  pbl_test_assert_ptr_eq(s_work, &work);
}

PBL_TEST(events, to_kernel_queues) {
  pbl_test_assert_ptr_eq(event_get_to_kernel_queue(PebbleTask_SysWorkqHigh), prv_kernel_queue());
  pbl_test_assert_ptr_eq(event_get_to_kernel_queue(PebbleTask_Main),
                         event_kernel_to_kernel_event_queue());
  pbl_test_assert(event_get_to_kernel_queue(PebbleTask_App) != prv_kernel_queue());
  pbl_test_assert_panic(event_get_to_kernel_queue(PebbleTask_BTHost));
}

PBL_TEST(events, nothing_to_take) {
  PebbleEvent e;
  pbl_test_assert(!event_take(&e));
}

PBL_TEST(events, main_posts_to_itself_first) {
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  event_put(&(PebbleEvent){.type = PEBBLE_TICK_EVENT});
  stub_pebble_tasks_set_current(PebbleTask_Main);
  event_put(&(PebbleEvent){.type = PEBBLE_BUTTON_UP_EVENT});

  pbl_test_assert_eq(prv_take().type, PEBBLE_BUTTON_UP_EVENT);
  pbl_test_assert_eq(prv_take().type, PEBBLE_TICK_EVENT);
  PebbleEvent e;
  pbl_test_assert(!event_take(&e));
}

PBL_TEST(events, kernel_queue_before_processes) {
  event_put_from_process(PebbleTask_App, &(PebbleEvent){.type = PEBBLE_RENDER_READY_EVENT});
  event_put_from_process(PebbleTask_Worker, &(PebbleEvent){.type = PEBBLE_PROCESS_KILL_EVENT});
  event_put_isr(&(PebbleEvent){.type = PEBBLE_TICK_EVENT});

  event_put_isr(&(PebbleEvent){.type = PEBBLE_CALLBACK_EVENT, .callback.callback = prv_callback_b});

  pbl_test_assert_eq(prv_take().type, PEBBLE_TICK_EVENT);
  pbl_test_assert_ptr_eq(prv_take().callback.callback, prv_callback_b);
  pbl_test_assert_eq(prv_take().type, PEBBLE_RENDER_READY_EVENT);
  pbl_test_assert_eq(prv_take().type, PEBBLE_PROCESS_KILL_EVENT);
}

PBL_TEST(events, activated_queue_served_first) {
  event_put_from_process(PebbleTask_App, &(PebbleEvent){.type = PEBBLE_RENDER_READY_EVENT});
  event_put_from_process(PebbleTask_Worker, &(PebbleEvent){.type = PEBBLE_PROCESS_KILL_EVENT});

  s_forced_activation = event_get_to_kernel_queue(PebbleTask_Worker);
  pbl_test_assert_eq(prv_take().type, PEBBLE_PROCESS_KILL_EVENT);
  // The worker queue is empty now: fall back to the app's.
  pbl_test_assert_eq(prv_take().type, PEBBLE_RENDER_READY_EVENT);

  // An empty activated kernel queue yields nothing.
  s_forced_activation = prv_kernel_queue();
  PebbleEvent e;
  pbl_test_assert(!event_take(&e));

  event_put_from_process(PebbleTask_Worker, &(PebbleEvent){.type = PEBBLE_PROCESS_KILL_EVENT});
  pbl_test_assert_eq(prv_take().type, PEBBLE_PROCESS_KILL_EVENT);
}

PBL_TEST(events, try_put_fails_on_full_queue) {
  PebbleEvent e = {.type = PEBBLE_CALLBACK_EVENT, .callback.callback = prv_callback_a};
  int num_put = 0;
  while (event_try_put_from_process(PebbleTask_SysWorkq, &e)) {
    num_put++;
  }
  pbl_test_assert_eq(num_put, 32);
  pbl_test_assert_eq(s_num_resets, 0);

  for (int i = 0; i < num_put; i++) {
    PebbleEvent taken = prv_take();
    pbl_test_assert_ptr_eq(taken.callback.callback, prv_callback_a);
  }
}

PBL_TEST(events, full_queue_resets) {
  PebbleEvent none;
  pbl_test_assert(!event_take(&none));
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  // More distinct callbacks than the tracker holds.
  for (uintptr_t i = 0; i < 31; i++) {
    PebbleEvent e = {
      .type = PEBBLE_CALLBACK_EVENT,
      .callback.callback = (void (*)(void *))(0x1000 + i)
    };
    event_put(&e);
  }
  event_put(&(PebbleEvent){.type = PEBBLE_TICK_EVENT});

  PebbleEvent e = {.type = PEBBLE_CALLBACK_EVENT, .callback.callback = prv_callback_b};
  pbl_test_assert_panic(event_put(&e));
  pbl_test_assert_eq(s_num_resets, 1);
  pbl_test_assert_eq(s_reboot_reason.code, RebootReasonCode_EventQueueFull);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event,
                     (uint32_t)(uintptr_t)prv_callback_b);
  pbl_test_assert_eq(s_reboot_reason.event_queue.current_event, 0);

  pbl_test_assert_panic(event_put_isr(&(PebbleEvent){.type = PEBBLE_TICK_EVENT}));
  pbl_test_assert_eq(s_num_resets, 2);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event, PEBBLE_TICK_EVENT);

  // The current event is the one being handled when the queue overflowed.
  PebbleEvent taken = prv_take();
  pbl_test_assert_eq((uintptr_t)taken.callback.callback, 0x1000);
  event_put(&(PebbleEvent){.type = PEBBLE_TICK_EVENT});
  pbl_test_assert_panic(event_put(&(PebbleEvent){.type = PEBBLE_TICK_EVENT}));
  pbl_test_assert_eq(s_reboot_reason.event_queue.current_event, 0x1000);
}

PBL_TEST(events, full_process_queue_resets) {
  for (int i = 0; i < 10; i++) {
    event_put_from_process(PebbleTask_App, &(PebbleEvent){.type = PEBBLE_RENDER_READY_EVENT});
  }
  pbl_test_assert_panic(
      event_put_from_process(PebbleTask_App, &(PebbleEvent){.type = PEBBLE_RENDER_READY_EVENT}));
  pbl_test_assert_eq(s_num_resets, 1);
  pbl_test_assert_eq(s_reboot_reason.event_queue.dropped_event, PEBBLE_RENDER_READY_EVENT);
}

static void prv_check_buffer(PebbleEvent e, void *expected) {
  pbl_test_assert_ptr_eq(event_get_buffer(&e), expected);
  event_clear_buffer(&e);
  pbl_test_assert_ptr_eq(event_get_buffer(&e), nullptr);
}

PBL_TEST(events, buffers) {
  uint8_t buf[1];

  prv_check_buffer(
      (PebbleEvent){
        .type = PEBBLE_SYS_NOTIFICATION_EVENT,
        .sys_notification = {.type = NotificationActionResult, .action_result = (void *)buf}
      },
      buf);
  const PebbleSysNotificationType id_types[] = {
    NotificationAdded, NotificationRemoved, NotificationActedUpon
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(id_types); i++) {
    prv_check_buffer(
        (PebbleEvent){
          .type = PEBBLE_SYS_NOTIFICATION_EVENT,
          .sys_notification = {.type = id_types[i], .notification_id = (void *)buf}
        },
        buf);
  }
  prv_check_buffer(
      (PebbleEvent){.type = PEBBLE_SYS_NOTIFICATION_EVENT, .sys_notification = {.type = 0x7f}},
      nullptr);
  prv_check_buffer((PebbleEvent){.type = PEBBLE_BLOBDB_EVENT, .blob_db.key = buf}, buf);

  PebbleEvent pair = {.type = PEBBLE_BT_PAIRING_EVENT};
  pair.bluetooth.pair.type = PebbleBluetoothPairEventTypePairingUserConfirmation;
  pair.bluetooth.pair.confirmation_info = (void *)buf;
  prv_check_buffer(pair, buf);
  pair.bluetooth.pair.type = PebbleBluetoothPairEventTypePairingComplete;
  prv_check_buffer(pair, nullptr);

  prv_check_buffer((PebbleEvent){.type = PEBBLE_APP_LAUNCH_EVENT, .launch_app.data = (void *)buf},
                   buf);
  prv_check_buffer(
      (PebbleEvent){.type = PEBBLE_VOICE_SERVICE_EVENT, .voice_service.data = (void *)buf}, buf);
  prv_check_buffer(
      (PebbleEvent){.type = PEBBLE_REMINDER_EVENT, .reminder.reminder_id = (void *)buf}, buf);
  prv_check_buffer(
      (PebbleEvent){.type = PEBBLE_APP_GLANCE_EVENT, .app_glance.app_uuid = (void *)buf}, buf);
  prv_check_buffer(
      (PebbleEvent){.type = PEBBLE_TIMELINE_PEEK_EVENT, .timeline_peek.item_id = (void *)buf}, buf);
  prv_check_buffer((PebbleEvent){.type = PEBBLE_TICK_EVENT}, nullptr);
}

PBL_TEST(events, cleanup_frees_buffer) {
  PebbleEvent e = {.type = PEBBLE_BLOBDB_EVENT, .blob_db = {.key = pbl_malloc(8), .key_len = 8}};
  event_cleanup(&e);
  pbl_test_assert_eq(e.type, 0);
  pbl_test_assert_ptr_eq(e.blob_db.key, nullptr);

  // Events without a buffer are only cleared.
  e = (PebbleEvent){.type = PEBBLE_TICK_EVENT};
  event_cleanup(&e);
  pbl_test_assert_eq(e.type, 0);
}

PBL_TEST(events, reset_process_queue) {
  event_put_from_process(PebbleTask_App,
                         &(PebbleEvent){.type = PEBBLE_BLOBDB_EVENT, .blob_db.key = pbl_malloc(4)});
  event_put_from_process(PebbleTask_App, &(PebbleEvent){.type = PEBBLE_RENDER_READY_EVENT});
  event_put_from_process(PebbleTask_Worker, &(PebbleEvent){.type = PEBBLE_PROCESS_KILL_EVENT});

  event_reset_from_process_queue(PebbleTask_App);
  // Main reads the queues from the processes
  pbl_test_assert_eq(event_service_cleanup_fake.call_count, 2);
  pbl_test_assert_eq(event_service_cleanup_fake.arg1_val, PebbleTask_Main);
  pbl_test_assert_eq(app_outbox_service_cleanup_event_fake.call_count, 2);
  pbl_test_assert_eq(pbl_msgq_num_used(event_get_to_kernel_queue(PebbleTask_App)), 0);
  pbl_test_assert_eq(pbl_msgq_num_used(event_get_to_kernel_queue(PebbleTask_Worker)), 1);

  event_reset_from_process_queue(PebbleTask_Worker);
  pbl_test_assert_eq(event_service_cleanup_fake.call_count, 3);
  pbl_test_assert_eq(event_service_cleanup_fake.arg1_val, PebbleTask_Main);
  pbl_test_assert_eq(pbl_msgq_num_used(event_get_to_kernel_queue(PebbleTask_Worker)), 0);

  pbl_test_assert_panic(event_reset_from_process_queue(PebbleTask_Main));
}
