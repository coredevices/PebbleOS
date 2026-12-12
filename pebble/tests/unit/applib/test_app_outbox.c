/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/app_outbox.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/services/app_outbox_service.h>

extern void app_outbox_service_deinit(void);
extern uint32_t app_outbox_service_max_pending_messages(AppOutboxServiceTag tag);
extern uint32_t app_outbox_service_max_message_length(AppOutboxServiceTag tag);

////////////////////////////////////////////////////////////////////////////////////////////////////
// Fakes & Stubs

#include <pbl/kernel/malloc.h>

#include <fake_kernel_malloc.h>
#include <fake_pebble_tasks.h>
#include <stubs_syscall_internal.h>

static EventServiceInfo s_app_state_app_outbox_subscription_info;
EventServiceInfo *app_state_get_app_outbox_subscription_info(void) {
  return &s_app_state_app_outbox_subscription_info;
}

void event_service_client_subscribe(EventServiceInfo *service_info) {
}

void sys_send_pebble_event_to_kernel(PebbleEvent *event) {
  pbl_test_assert_eq(event->type, PEBBLE_APP_OUTBOX_MSG_EVENT);
  event->callback.callback(event->callback.data);
}

static int s_num_app_outbox_events_sent;
bool process_manager_send_event_to_process(PebbleTask task, PebbleEvent *e) {
  pbl_test_assert_eq(e->type, PEBBLE_APP_OUTBOX_SENT_EVENT);
  pbl_test_assert(e->app_outbox_sent.sent_handler);
  e->app_outbox_sent.sent_handler(e->app_outbox_sent.status, e->app_outbox_sent.cb_ctx);
  ++s_num_app_outbox_events_sent;
  return true;
}

void app_message_outbox_handle_app_outbox_message_sent(AppOutboxStatus status, void *cb_ctx) {
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Helpers

static int s_num_message_handler_calls;
static AppOutboxMessage *s_last_message;
static void prv_message_handler(AppOutboxMessage *message) {
  s_last_message = message;
  ++s_num_message_handler_calls;
}

static int s_num_sent_handler_called;
static AppOutboxStatus s_last_sent_status;
static void *s_expected_cb_ctx = (void *)0x77777777;
void test_app_outbox_sent_handler(AppOutboxStatus status, void *cb_ctx) {
  pbl_test_assert_ptr_eq(s_expected_cb_ctx, cb_ctx);
  s_last_sent_status = status;
  ++s_num_sent_handler_called;
}

#define assert_sent_cb_last_status(expected_status) \
  pbl_test_assert_eq(s_last_sent_status, expected_status)

////////////////////////////////////////////////////////////////////////////////////////////////////
// Tests

static uint8_t *s_test_data;
static size_t s_test_data_length;

PBL_TEST_SETUP(app_outbox) {
  fake_kernel_malloc_init();
  fake_kernel_malloc_enable_stats(true);

  s_test_data_length = app_outbox_service_max_message_length(AppOutboxServiceTagUnitTest);
  s_test_data = pbl_malloc(s_test_data_length);
  memset(s_test_data, 0x88, s_test_data_length);

  s_num_sent_handler_called = 0;
  s_num_app_outbox_events_sent = 0;
  s_num_message_handler_calls = 0;
  s_last_message = nullptr;

  stubs_syscall_init();
  s_app_state_app_outbox_subscription_info = (EventServiceInfo){};
  // set to something that is not expected anywhere in the tests:
  s_last_sent_status = AppOutboxStatusUserRangeEnd;

  app_outbox_service_init();
  app_outbox_init();
}

PBL_TEST_TEARDOWN(app_outbox) {
  app_outbox_service_deinit();

  pbl_free(s_test_data);
}

static size_t s_consumer_data_length = 1;

static void prv_register(void) {
  app_outbox_service_register(AppOutboxServiceTagUnitTest, prv_message_handler, PebbleTask_Main,
                              s_consumer_data_length);
}

PBL_TEST(app_outbox, register_twice_asserts) {
  prv_register();
  pbl_test_assert_panic(prv_register());
}

PBL_TEST(app_outbox, send_not_user_space_buffer) {
  // TODO: implement privilege escalation in unit tests
  return;
  pbl_test_assert_panic(app_outbox_send(nullptr, s_test_data_length, test_app_outbox_sent_handler,
                                        s_expected_cb_ctx));
  assert_syscall_failed();
}

// Disallowed, because it's not white-listed in app_outbox_service.c
static void prv_disallowed_sent_handler(AppOutboxStatus status, void *cb_ctx) {
}

PBL_TEST(app_outbox, send_disallowed_sent_handler) {
  prv_register();
  pbl_test_assert_panic(app_outbox_send(s_test_data, s_test_data_length,
                                        prv_disallowed_sent_handler, s_expected_cb_ctx));
  assert_syscall_failed();
}

PBL_TEST(app_outbox, send_max_length_exceeded) {
  prv_register();
  pbl_test_assert_panic(app_outbox_send(s_test_data, s_test_data_length + 1,
                                        test_app_outbox_sent_handler, s_expected_cb_ctx));
  assert_syscall_failed();
}

PBL_TEST(app_outbox, send_but_consumer_not_registered) {
  prv_register();
  app_outbox_service_unregister(AppOutboxServiceTagUnitTest);

  app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler, s_expected_cb_ctx);
  assert_sent_cb_last_status(AppOutboxStatusConsumerDoesNotExist);
}

PBL_TEST(app_outbox, send_but_max_pending_messages_reached) {
  prv_register();

  uint32_t max_pending_messages =
      app_outbox_service_max_pending_messages(AppOutboxServiceTagUnitTest);

  for (uint32_t i = 0; i < max_pending_messages; ++i) {
    app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler,
                    s_expected_cb_ctx);
    pbl_test_assert_eq(s_num_sent_handler_called, 0);
  }

  app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler, s_expected_cb_ctx);
  assert_sent_cb_last_status(AppOutboxStatusOutOfResources);
}

PBL_TEST(app_outbox, send_but_oom) {
  prv_register();
  fake_kernel_malloc_set_largest_free_block(0);
  app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler, s_expected_cb_ctx);
  assert_sent_cb_last_status(AppOutboxStatusOutOfMemory);
}

PBL_TEST(app_outbox, send_but_null_sent_handler) {
  prv_register();
  // Invalid data, so normally an event would get put to invoke the sent_handler,
  // but sent handler is NULL. Expect no events to be put.
  pbl_test_assert_panic(app_outbox_send(nullptr, 0, nullptr, s_expected_cb_ctx));
  pbl_test_assert_eq(s_num_app_outbox_events_sent, 0);
}

PBL_TEST(app_outbox, send) {
  fake_kernel_malloc_mark();

  prv_register();

  uint32_t max_pending_messages =
      app_outbox_service_max_pending_messages(AppOutboxServiceTagUnitTest);

  AppOutboxMessage *message[max_pending_messages];
  for (uint32_t i = 0; i < max_pending_messages; ++i) {
    app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler,
                    s_expected_cb_ctx);
    pbl_test_assert_eq(s_num_app_outbox_events_sent, 0);
    pbl_test_assert_eq(s_num_message_handler_calls, i + 1);
    pbl_test_assert(s_last_message);
    pbl_test_assert_ptr_eq(s_test_data, s_last_message->data);
    pbl_test_assert_eq(s_test_data_length, s_last_message->length);

    pbl_test_assert(!app_outbox_service_is_message_cancelled(s_last_message));

    message[i] = s_last_message;
  }

  for (uint32_t i = 0; i < max_pending_messages; ++i) {
    app_outbox_service_consume_message(message[i], AppOutboxStatusSuccess);
    pbl_test_assert_eq(s_num_app_outbox_events_sent, i + 1);
    assert_sent_cb_last_status(AppOutboxStatusSuccess);
  }

  fake_kernel_malloc_mark_assert_equal();
}

PBL_TEST(app_outbox, unregister_with_pending_message) {
  fake_kernel_malloc_mark();

  prv_register();
  app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler, s_expected_cb_ctx);
  pbl_test_assert(s_last_message);

  app_outbox_service_unregister(AppOutboxServiceTagUnitTest);
  pbl_test_assert_eq(s_num_app_outbox_events_sent, 1);
  assert_sent_cb_last_status(AppOutboxStatusConsumerDoesNotExist);

  pbl_test_assert(app_outbox_service_is_message_cancelled(s_last_message));
  // the consumer must call ..._consume_message(), to free the resources:
  app_outbox_service_consume_message(s_last_message, AppOutboxStatusSuccess);

  // sent_handler shouldn't get called again, it's already been called:
  pbl_test_assert_eq(s_num_app_outbox_events_sent, 1);

  fake_kernel_malloc_mark_assert_equal();
}

PBL_TEST(app_outbox, cleanup_all_with_pending_message) {
  fake_kernel_malloc_mark();

  prv_register();
  app_outbox_send(s_test_data, s_test_data_length, test_app_outbox_sent_handler, s_expected_cb_ctx);
  pbl_test_assert(s_last_message);

  app_outbox_service_cleanup_all_pending_messages();

  // sent_handler shouldn't get called when cleaning up:
  pbl_test_assert_eq(s_num_app_outbox_events_sent, 0);

  pbl_test_assert(app_outbox_service_is_message_cancelled(s_last_message));
  // the consumer must call ..._consume_message(), to free the resources:
  app_outbox_service_consume_message(s_last_message, AppOutboxStatusSuccess);

  fake_kernel_malloc_mark_assert_equal();
}
