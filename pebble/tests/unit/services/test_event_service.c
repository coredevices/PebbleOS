/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_msgq.h"
#include "fake_pebble_tasks.h"

#include <stdlib.h>

#include <pbl/kernel/malloc.h>
#include <pbl/util/uuid.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/event_service.h>
#include <pebble/syscall/syscall.h>

DEFINE_FFF_GLOBALS;

FAKE_VOID_FUNC(event_service_client_handle_event, PebbleEvent *);
FAKE_VOID_FUNC(app_manager_close_current_app, bool);
FAKE_VOID_FUNC(worker_manager_close_current_worker, bool);
FAKE_VOID_FUNC(prv_add_subscriber, PebbleTask);
FAKE_VOID_FUNC(prv_remove_subscriber, PebbleTask);

#define FAKES(FAKE)                         \
  FAKE(event_service_client_handle_event)   \
  FAKE(app_manager_close_current_app)       \
  FAKE(worker_manager_close_current_worker) \
  FAKE(prv_add_subscriber)                  \
  FAKE(prv_remove_subscriber)

static PebbleProcessMd s_app_md;
static PebbleProcessMd s_worker_md;
static const PebbleProcessMd *s_current_app_md;
static const PebbleProcessMd *s_current_worker_md;

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return s_current_app_md;
}

const PebbleProcessMd *worker_manager_get_current_worker_md(void) {
  return s_current_worker_md;
}

const PebbleProcessMd *sys_process_manager_get_current_process_md(void) {
  return (pebble_task_get_current() == PebbleTask_Worker) ? s_current_worker_md : s_current_app_md;
}

// Blob DB events carry a heap buffer in their key.
void *event_get_buffer(PebbleEvent *event) {
  return (event->type == PEBBLE_BLOBDB_EVENT) ? event->blob_db.key : nullptr;
}

void event_clear_buffer(PebbleEvent *event) {
  if (event->type == PEBBLE_BLOBDB_EVENT) {
    event->blob_db.key = nullptr;
  }
}

static int s_num_deinit;

void event_deinit(PebbleEvent *event) {
  s_num_deinit++;
  pbl_free(event_get_buffer(event));
  event_clear_buffer(event);
}

#define QUEUE_DEPTH 2

static PBL_MSGQ_DEFINE(s_app_queue, sizeof(PebbleEvent), QUEUE_DEPTH);
static PBL_MSGQ_DEFINE(s_worker_queue, sizeof(PebbleEvent), QUEUE_DEPTH);
static PBL_MSGQ_DEFINE(s_kernel_queue, sizeof(PebbleEvent), QUEUE_DEPTH);

static const Uuid s_uuid_a = {0xa1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
static const Uuid s_uuid_b = {0xb2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2};

static void prv_subscribe(PebbleTask task, PebbleEventType type, struct pbl_msgq *queue) {
  event_service_handle_subscription(&(PebbleSubscriptionEvent){
    .subscribe = true,
    .task = task,
    .event_type = type,
    .event_queue = queue,
  });
}

static void prv_unsubscribe(PebbleTask task, PebbleEventType type) {
  event_service_handle_subscription(&(PebbleSubscriptionEvent){
    .subscribe = false,
    .task = task,
    .event_type = type,
  });
}

static uint8_t *prv_buffer(void) {
  uint8_t *buf = pbl_malloc(4);
  pbl_test_assert(buf);
  return buf;
}

static PebbleEvent prv_blob_event(uint8_t *buf) {
  return (PebbleEvent){
    .type = PEBBLE_BLOBDB_EVENT,
    .blob_db = {.key = buf, .key_len = 4},
  };
}

static PebbleEvent prv_get(struct pbl_msgq *queue) {
  PebbleEvent e = {};
  pbl_test_assert_eq(pbl_msgq_get(queue, &e, PBL_NO_WAIT), 0);
  return e;
}

PBL_TEST_SETUP(event_service) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  fake_msgq_reset();
  stub_pebble_tasks_set_current(PebbleTask_Main);
  s_num_deinit = 0;
  s_app_md = (PebbleProcessMd){.uuid = s_uuid_a, .is_unprivileged = true};
  s_worker_md = (PebbleProcessMd){.uuid = s_uuid_a, .is_unprivileged = true};
  s_current_app_md = &s_app_md;
  s_current_worker_md = &s_worker_md;
  event_service_system_init();
}

PBL_TEST_TEARDOWN(event_service) {
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    event_service_clear_process_subscriptions(task);
  }
  fake_msgq_reset();
}

PBL_TEST(event_service, subscribe_routes_to_queues) {
  event_service_init(PEBBLE_CALLBACK_EVENT, prv_add_subscriber, prv_remove_subscriber);

  prv_subscribe(PebbleTask_App, PEBBLE_CALLBACK_EVENT, &s_app_queue);
  prv_subscribe(PebbleTask_Worker, PEBBLE_CALLBACK_EVENT, &s_worker_queue);
  pbl_test_assert_eq(prv_add_subscriber_fake.call_count, 2);
  pbl_test_assert_eq(prv_add_subscriber_fake.arg0_history[0], PebbleTask_App);
  pbl_test_assert_eq(prv_add_subscriber_fake.arg0_history[1], PebbleTask_Worker);

  // A second subscription is ignored.
  prv_subscribe(PebbleTask_App, PEBBLE_CALLBACK_EVENT, &s_app_queue);
  pbl_test_assert_eq(prv_add_subscriber_fake.call_count, 2);

  PebbleEvent e = {.type = PEBBLE_CALLBACK_EVENT};
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 1);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_worker_queue), 1);
  pbl_test_assert_eq(prv_get(&s_app_queue).type, PEBBLE_CALLBACK_EVENT);
  pbl_test_assert_eq(event_service_client_handle_event_fake.call_count, 0);

  // Masked out tasks get nothing.
  e.task_mask = 1 << PebbleTask_Worker;
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 1);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_worker_queue), 1);

  prv_unsubscribe(PebbleTask_App, PEBBLE_CALLBACK_EVENT);
  pbl_test_assert_eq(prv_remove_subscriber_fake.call_count, 1);
  pbl_test_assert_eq(prv_remove_subscriber_fake.arg0_val, PebbleTask_App);
  prv_unsubscribe(PebbleTask_Worker, PEBBLE_CALLBACK_EVENT);
  pbl_test_assert_eq(prv_remove_subscriber_fake.call_count, 2);
  pbl_test_assert_eq(prv_remove_subscriber_fake.arg0_val, PebbleTask_Worker);
}

PBL_TEST(event_service, subscribe_creates_service) {
  PebbleEvent e = {.type = PEBBLE_COMPASS_DATA_EVENT};
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 0);

  event_service_subscribe_from_main(&(PebbleSubscriptionEvent){
    .subscribe = true,
    .task = PebbleTask_App,
    .event_type = PEBBLE_COMPASS_DATA_EVENT,
    .event_queue = &s_app_queue,
  });
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 1);
}

PBL_TEST(event_service, unsubscribe_invalid) {
  // Out of range, no service, not subscribed: all ignored.
  event_service_handle_subscription(&(PebbleSubscriptionEvent){
    .subscribe = true,
    .task = PebbleTask_App,
    .event_type = PEBBLE_NUM_EVENTS,
  });
  prv_unsubscribe(PebbleTask_App, PEBBLE_PROCESS_DEINIT_EVENT);
  event_service_init(PEBBLE_PROCESS_DEINIT_EVENT, nullptr, prv_remove_subscriber);
  prv_unsubscribe(PebbleTask_App, PEBBLE_PROCESS_DEINIT_EVENT);
  pbl_test_assert_eq(prv_remove_subscriber_fake.call_count, 0);
}

PBL_TEST(event_service, no_service_no_delivery) {
  PebbleEvent e = {.type = PEBBLE_ACCEL_SHAKE_EVENT};
  event_service_handle_event(&e);
  pbl_test_assert_eq(event_service_client_handle_event_fake.call_count, 0);
}

PBL_TEST(event_service, current_task_handled_inline) {
  event_service_init(PEBBLE_BUTTON_UP_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_Main, PEBBLE_BUTTON_UP_EVENT, &s_kernel_queue);
  prv_subscribe(PebbleTask_App, PEBBLE_BUTTON_UP_EVENT, &s_app_queue);

  PebbleEvent e = {.type = PEBBLE_BUTTON_UP_EVENT};
  event_service_handle_event(&e);
  pbl_test_assert_eq(event_service_client_handle_event_fake.call_count, 1);
  pbl_test_assert_ptr_eq(event_service_client_handle_event_fake.arg0_val, &e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_kernel_queue), 0);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 1);

  e.task_mask = 1 << PebbleTask_Main;
  event_service_handle_event(&e);
  pbl_test_assert_eq(event_service_client_handle_event_fake.call_count, 1);
}

PBL_TEST(event_service, clear_process_subscriptions) {
  event_service_init(PEBBLE_CALLBACK_EVENT, nullptr, prv_remove_subscriber);
  event_service_init(PEBBLE_PROCESS_DEINIT_EVENT, nullptr, prv_remove_subscriber);
  prv_subscribe(PebbleTask_App, PEBBLE_CALLBACK_EVENT, &s_app_queue);
  prv_subscribe(PebbleTask_App, PEBBLE_PROCESS_DEINIT_EVENT, &s_app_queue);
  prv_subscribe(PebbleTask_Worker, PEBBLE_CALLBACK_EVENT, &s_worker_queue);

  event_service_clear_process_subscriptions(PebbleTask_App);
  pbl_test_assert_eq(prv_remove_subscriber_fake.call_count, 2);
  pbl_test_assert_eq(prv_remove_subscriber_fake.arg0_history[0], PebbleTask_App);
  pbl_test_assert_eq(prv_remove_subscriber_fake.arg0_history[1], PebbleTask_App);

  PebbleEvent e = {.type = PEBBLE_CALLBACK_EVENT};
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 0);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_worker_queue), 1);
}

PBL_TEST(event_service, full_queue_closes_unprivileged_app) {
  event_service_init(PEBBLE_CALLBACK_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_CALLBACK_EVENT, &s_app_queue);
  prv_subscribe(PebbleTask_Worker, PEBBLE_CALLBACK_EVENT, &s_worker_queue);

  PebbleEvent e = {.type = PEBBLE_CALLBACK_EVENT};
  for (int i = 0; i < QUEUE_DEPTH; i++) {
    event_service_handle_event(&e);
  }
  pbl_test_assert_eq(app_manager_close_current_app_fake.call_count, 0);

  event_service_handle_event(&e);
  pbl_test_assert_eq(app_manager_close_current_app_fake.call_count, 1);
  pbl_test_assert(!app_manager_close_current_app_fake.arg0_val);
  pbl_test_assert_eq(worker_manager_close_current_worker_fake.call_count, 1);
  pbl_test_assert(!worker_manager_close_current_worker_fake.arg0_val);

  // Once there is room again, delivery resumes.
  prv_get(&s_app_queue);
  prv_get(&s_worker_queue);
  event_service_handle_event(&e);
  pbl_test_assert_eq(app_manager_close_current_app_fake.call_count, 1);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), QUEUE_DEPTH);
}

PBL_TEST(event_service, full_queue_of_privileged_app_asserts) {
  s_app_md.is_unprivileged = false;
  event_service_init(PEBBLE_CALLBACK_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_CALLBACK_EVENT, &s_app_queue);

  PebbleEvent e = {.type = PEBBLE_CALLBACK_EVENT};
  for (int i = 0; i < QUEUE_DEPTH; i++) {
    event_service_handle_event(&e);
  }
  pbl_test_assert_panic(event_service_handle_event(&e));
  pbl_test_assert_eq(app_manager_close_current_app_fake.call_count, 0);
}

PBL_TEST(event_service, buffer_freed_by_last_task) {
  event_service_init(PEBBLE_BLOBDB_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_BLOBDB_EVENT, &s_app_queue);
  prv_subscribe(PebbleTask_Worker, PEBBLE_BLOBDB_EVENT, &s_worker_queue);

  uint8_t *buf = prv_buffer();
  PebbleEvent e = prv_blob_event(buf);
  event_service_handle_event(&e);
  // The service owns the buffer now.
  pbl_test_assert_ptr_eq(e.blob_db.key, nullptr);

  PebbleEvent app_e = prv_get(&s_app_queue);
  PebbleEvent worker_e = prv_get(&s_worker_queue);
  pbl_test_assert_ptr_eq(app_e.blob_db.key, buf);

  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(event_service_is_known_buffer(buf, PEBBLE_BLOBDB_EVENT));
  pbl_test_assert(!event_service_is_known_buffer(buf, PEBBLE_CALLBACK_EVENT));
  pbl_test_assert(!event_service_is_known_buffer(nullptr, PEBBLE_BLOBDB_EVENT));
  sys_event_service_cleanup(&app_e);
  // The worker still needs it.
  pbl_test_assert_ptr_eq(app_e.blob_db.key, nullptr);
  pbl_test_assert_eq(s_num_deinit, 0);
  pbl_test_assert(!event_service_is_known_buffer(buf, PEBBLE_BLOBDB_EVENT));

  stub_pebble_tasks_set_current(PebbleTask_Worker);
  pbl_test_assert(event_service_is_known_buffer(buf, PEBBLE_BLOBDB_EVENT));
  sys_event_service_cleanup(&worker_e);
  pbl_test_assert_eq(s_num_deinit, 1);
  pbl_test_assert(!event_service_is_known_buffer(buf, PEBBLE_BLOBDB_EVENT));

  // Unknown buffers are left alone.
  PebbleEvent other = {.type = PEBBLE_CALLBACK_EVENT};
  sys_event_service_cleanup(&other);
  pbl_test_assert_eq(s_num_deinit, 1);
}

PBL_TEST(event_service, buffer_without_subscribers_not_stolen) {
  event_service_init(PEBBLE_BLOBDB_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_BLOBDB_EVENT, &s_app_queue);

  uint8_t *buf = prv_buffer();
  PebbleEvent e = prv_blob_event(buf);
  e.task_mask = 1 << PebbleTask_App;
  event_service_handle_event(&e);
  pbl_test_assert_ptr_eq(e.blob_db.key, buf);
  pbl_free(buf);
}

PBL_TEST(event_service, claimed_buffer) {
  event_service_init(PEBBLE_BLOBDB_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_BLOBDB_EVENT, &s_app_queue);

  uint8_t *buf = prv_buffer();
  PebbleEvent e = prv_blob_event(buf);
  event_service_handle_event(&e);
  PebbleEvent app_e = prv_get(&s_app_queue);

  stub_pebble_tasks_set_current(PebbleTask_App);
  void *ref = event_service_claim_buffer(&app_e);
  pbl_test_assert(ref);
  // Only one claim at a time.
  pbl_test_assert_ptr_eq(event_service_claim_buffer(&app_e), nullptr);

  // The claim keeps the buffer past the cleanup of the event.
  sys_event_service_cleanup(&app_e);
  pbl_test_assert_eq(s_num_deinit, 0);
  pbl_test_assert_ptr_eq(app_e.blob_db.key, nullptr);

  event_service_free_claimed_buffer(ref);
  event_service_free_claimed_buffer(nullptr);

  PebbleEvent other = {.type = PEBBLE_CALLBACK_EVENT};
  pbl_test_assert_ptr_eq(event_service_claim_buffer(&other), nullptr);
}

PBL_TEST(event_service, claimed_buffer_released_first) {
  event_service_init(PEBBLE_BLOBDB_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_BLOBDB_EVENT, &s_app_queue);

  uint8_t *buf = prv_buffer();
  PebbleEvent e = prv_blob_event(buf);
  event_service_handle_event(&e);
  PebbleEvent app_e = prv_get(&s_app_queue);

  stub_pebble_tasks_set_current(PebbleTask_App);
  void *ref = event_service_claim_buffer(&app_e);
  pbl_test_assert(ref);
  // Releasing the claim while the app still holds the event keeps the buffer.
  event_service_free_claimed_buffer(ref);
  pbl_test_assert(event_service_is_known_buffer(buf, PEBBLE_BLOBDB_EVENT));
  // Freeing an unclaimed buffer does nothing.
  event_service_free_claimed_buffer(ref);
  pbl_test_assert(event_service_is_known_buffer(buf, PEBBLE_BLOBDB_EVENT));

  sys_event_service_cleanup(&app_e);
  pbl_test_assert_eq(s_num_deinit, 1);
}

PBL_TEST(event_service, plugin_service_index) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  const int16_t own = sys_event_service_get_plugin_service_index(nullptr);
  pbl_test_assert_gt(own, 0);
  pbl_test_assert_eq(sys_event_service_get_plugin_service_index(&s_uuid_a), own);

  const int16_t other = sys_event_service_get_plugin_service_index(&s_uuid_b);
  pbl_test_assert_gt(other, 0);
  pbl_test_assert_ne(other, own);

  // Worker gets the same index for the same UUID.
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  pbl_test_assert_eq(sys_event_service_get_plugin_service_index(&s_uuid_a), own);
}

PBL_TEST(event_service, plugin_event_only_to_own_processes) {
  stub_pebble_tasks_set_current(PebbleTask_App);
  const int16_t index_a = sys_event_service_get_plugin_service_index(&s_uuid_a);
  const int16_t index_b = sys_event_service_get_plugin_service_index(&s_uuid_b);
  stub_pebble_tasks_set_current(PebbleTask_Main);

  event_service_init(PEBBLE_PLUGIN_SERVICE_EVENT, nullptr, nullptr);
  prv_subscribe(PebbleTask_App, PEBBLE_PLUGIN_SERVICE_EVENT, &s_app_queue);
  prv_subscribe(PebbleTask_Worker, PEBBLE_PLUGIN_SERVICE_EVENT, &s_worker_queue);

  PebbleEvent e = {
    .type = PEBBLE_PLUGIN_SERVICE_EVENT,
    .plugin_service = {.service_index = index_a},
  };
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 1);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_worker_queue), 1);

  // An index of another app reaches neither process.
  e = (PebbleEvent){
    .type = PEBBLE_PLUGIN_SERVICE_EVENT,
    .plugin_service = {.service_index = index_b},
  };
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 1);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_worker_queue), 1);

  // Without a running worker, only the app gets it.
  s_current_worker_md = nullptr;
  e = (PebbleEvent){
    .type = PEBBLE_PLUGIN_SERVICE_EVENT,
    .plugin_service = {.service_index = index_a},
  };
  event_service_handle_event(&e);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_app_queue), 2);
  pbl_test_assert_eq(pbl_msgq_num_used(&s_worker_queue), 1);
}

PBL_TEST(event_service, plugin_service_index_from_user) {
  extern bool s_from_user;
  stub_pebble_tasks_set_current(PebbleTask_App);
  s_from_user = true;
  pbl_test_assert_eq(sys_event_service_get_plugin_service_index(&s_uuid_b), -1);
  pbl_test_assert_gt(sys_event_service_get_plugin_service_index(&s_uuid_a), 0);
  pbl_test_assert_gt(sys_event_service_get_plugin_service_index(nullptr), 0);
  s_from_user = false;
}

PBL_TEST(event_service, plugin_index_reuse) {
  // Fill every free index, then free them all by clearing the holders.
  stub_pebble_tasks_set_current(PebbleTask_App);
  int num_ok = 0;
  for (int i = 0; i < CONFIG_SERVICE_EVENT_SERVICE_MAX_PLUGIN_SERVICES; i++) {
    Uuid uuid = {0xcc, (uint8_t)i};
    const int16_t index = sys_event_service_get_plugin_service_index(&uuid);
    pbl_test_assert_gt(index, 0);
    pbl_test_assert_le(index, CONFIG_SERVICE_EVENT_SERVICE_MAX_PLUGIN_SERVICES);
    num_ok++;
  }
  pbl_test_assert_eq(num_ok, CONFIG_SERVICE_EVENT_SERVICE_MAX_PLUGIN_SERVICES);

  Uuid extra = {0xdd};
  pbl_test_assert_eq(sys_event_service_get_plugin_service_index(&extra), -1);

  // Released indexes are given out again.
  event_service_clear_process_subscriptions(PebbleTask_App);
  const int16_t reused = sys_event_service_get_plugin_service_index(&extra);
  pbl_test_assert_gt(reused, 0);
  pbl_test_assert_le(reused, CONFIG_SERVICE_EVENT_SERVICE_MAX_PLUGIN_SERVICES);
}

bool s_from_user;

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}
