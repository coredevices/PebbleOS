/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>
#include <pbl/util/list.h>

#include <pebble/applib/app_message/app_message_internal.h>
#include <pebble/applib/app_outbox.h>
#include <pebble/core/main_queue.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/app_message/app_message_sender.h>
#include <pebble/services/app_outbox_service.h>
#include <pebble/syscall/syscall.h>

PBL_LOG_MODULE_DEFINE(service_app_outbox_service, CONFIG_SERVICE_APP_OUTBOX_SERVICE_LOG_LEVEL);

static PBL_MUTEX_DEFINE(s_app_outbox_mutex);

typedef struct {
  AppOutboxMessage *head;
  AppOutboxMessageHandler message_handler;
  size_t consumer_data_length;
  PebbleTask consumer_task;
} AppOutboxConsumer;

//! Array with the consuming kernel services that have been registered at run-time:
static AppOutboxConsumer s_app_outbox_consumer[NumAppOutboxServiceTag];

////////////////////////////////////////////////////////////////////////////////////////////////////
// Declarations of permitted senders:

typedef struct {
  AppOutboxSentHandler sent_handler;
  size_t max_length;
  uint32_t max_pending_messages;
} AppOutboxSenderDef;

extern void app_message_outbox_handle_app_outbox_message_sent(AppOutboxStatus status, void *cb_ctx);

#ifdef UNITTEST
extern void test_app_outbox_sent_handler(AppOutboxStatus status, void *cb_ctx);
#endif

//! Constant array defining the allowed handlers and their restrictions:
static const AppOutboxSenderDef s_app_outbox_sender_defs[] = {
  [AppOutboxServiceTagAppMessageSender] =
      {
        .sent_handler = app_message_outbox_handle_app_outbox_message_sent,
        .max_length =
            (sizeof(AppMessageAppOutboxData) + APP_MSG_HDR_OVRHD_SIZE + APP_MSG_8K_DICT_SIZE),
        .max_pending_messages = 1,
      },
#ifdef UNITTEST
  [AppOutboxServiceTagUnitTest] = {
    .sent_handler = test_app_outbox_sent_handler,
    .max_length = 1,
    .max_pending_messages = 2,
  },
#endif
};

////////////////////////////////////////////////////////////////////////////////////////////////////
// Syscalls

static const AppOutboxSenderDef *prv_find_def_and_tag_by_handler(AppOutboxSentHandler sent_handler,
                                                                 AppOutboxServiceTag *tag_out) {
  for (AppOutboxServiceTag tag = 0; tag < NumAppOutboxServiceTag; ++tag) {
    if (s_app_outbox_sender_defs[tag].sent_handler == sent_handler) {
      if (tag_out) {
        *tag_out = tag;
      }
      return &s_app_outbox_sender_defs[tag];
    }
  }
  if (tag_out) {
    *tag_out = AppOutboxServiceTagInvalid;
  }
  return nullptr;
}

static void app_outbox_service_send(const uint8_t *data, size_t length,
                                    AppOutboxSentHandler sent_handler, void *cb_ctx);

PBL_SYSCALL(void, sys_app_outbox_send, (IN_BUF, const uint8_t *, data, length),
            (VAL, size_t, length), (VAL, AppOutboxSentHandler, sent_handler),
            (VAL, void *, cb_ctx)) {
  const AppOutboxSenderDef *def = prv_find_def_and_tag_by_handler(sent_handler, nullptr);
  if (!def) {
    PBL_LOG_ERR("AppOutbox sent_handler not allowed <%p>", sent_handler);
    pbl_syscall_fail();
  }

  const size_t max_length = def->max_length;
  if (length > max_length) {
    PBL_LOG_ERR("AppOutbox max_length exceeded %" PRIu32 " vs %" PRIu32, (uint32_t)length,
                (uint32_t)max_length);
    pbl_syscall_fail();
  }
  app_outbox_service_send(data, length, sent_handler, cb_ctx);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Helpers

static void prv_lock(void) {
  // Using one "global" lock for all app outboxes.
  // If needed, we could easily give each app outbox its own mutex, but it seems overkill right now.
  pbl_mutex_lock(&s_app_outbox_mutex, PBL_FOREVER);
}

static void prv_unlock(void) {
  pbl_mutex_unlock(&s_app_outbox_mutex);
}

static AppOutboxConsumer *prv_consumer_for_tag(AppOutboxServiceTag tag) {
  if (tag == AppOutboxServiceTagInvalid) {
    return nullptr;
  }
  AppOutboxConsumer *consumer = &s_app_outbox_consumer[tag];
  if (consumer->message_handler == nullptr) {
    return nullptr;
  }
  return consumer;
}

//! Result of a message, waiting for the app to take it
struct prv_sent {
  ListNode node;
  AppOutboxSentHandler sent_handler;
  void *cb_ctx;
  AppOutboxStatus status;
};

static ListNode *s_sent;

// Results come from a pool, so reporting one takes no heap and an app that leaves them untaken
// runs out of them.
#define SENT_POOL_SIZE 8
static struct prv_sent s_sent_pool[SENT_POOL_SIZE];
static bool s_sent_pool_used[SENT_POOL_SIZE];

static struct prv_sent *prv_sent_alloc(void) {
  for (int i = 0; i < SENT_POOL_SIZE; i++) {
    if (!s_sent_pool_used[i]) {
      s_sent_pool_used[i] = true;
      return &s_sent_pool[i];
    }
  }
  return nullptr;
}

static void prv_sent_free(struct prv_sent *sent) {
  s_sent_pool_used[sent - s_sent_pool] = false;
}

static bool prv_sent_filter(ListNode *node, void *data) {
  return node == data;
}

static void prv_schedule_sent_handler(AppOutboxSentHandler sent_handler, void *cb_ctx,
                                      AppOutboxStatus status) {
  if (!sent_handler) {
    return;
  }
  struct prv_sent *sent = prv_sent_alloc();
  if (!sent) {
    // As with a full queue, the app is not handling what it is sent
    PBL_LOG_WRN("Dropped an outbox result, closing the app");
    process_manager_put_kill_process_event(PebbleTask_App, false);
    return;
  }
  *sent = (struct prv_sent){
    .sent_handler = sent_handler,
    .cb_ctx = cb_ctx,
    .status = status,
  };
  s_sent = list_prepend(s_sent, &sent->node);
  process_manager_send_callback_event_to_process(PebbleTask_App, app_outbox__sent, sent);
}

PBL_SYSCALL(bool, sys_app_outbox_take_sent, (VAL, void *, token),
            (OUT, AppOutboxSentHandler *, sent_handler), (OUT, void **, cb_ctx),
            (OUT, AppOutboxStatus *, status)) {
  if (from_user && pebble_task_get_current() != PebbleTask_App) {
    pbl_syscall_fail();
  }

  bool found = false;
  prv_lock();
  {
    ListNode *node = list_find(s_sent, prv_sent_filter, token);
    if (node != nullptr) {
      struct prv_sent *sent = (struct prv_sent *)node;
      *sent_handler = sent->sent_handler;
      *cb_ctx = sent->cb_ctx;
      *status = sent->status;
      list_remove(node, &s_sent, nullptr);
      prv_sent_free(sent);
      found = true;
    }
  }
  prv_unlock();
  return found;
}

//! @note This executes on Main. The message is looked up first: it is freed if it was cancelled
//! before this ran.
static void prv_hand_to_consumer(void *data) {
  AppOutboxMessage *message = data;
  AppOutboxMessageHandler message_handler = nullptr;
  prv_lock();
  for (AppOutboxServiceTag tag = 0; tag < NumAppOutboxServiceTag; ++tag) {
    const AppOutboxConsumer *consumer = &s_app_outbox_consumer[tag];
    if (list_contains((ListNode *)consumer->head, data) && !message->with_consumer) {
      message->with_consumer = true;
      message_handler = consumer->message_handler;
    }
  }
  prv_unlock();
  if (message_handler) {
    message_handler(message);
  }
}

//! @note This executes on App Task, in sys_app_outbox_send(). The call is dropped if the app's
//! queue is reset first, the message is then freed with the app's other pending messages.
static void prv_schedule_consumer_message_handler(AppOutboxMessage *message) {
  main_queue_call_from_process(prv_hand_to_consumer, message);
}

static uint32_t prv_num_pending_messages(const AppOutboxConsumer *consumer) {
  return list_count((ListNode *)consumer->head);
}

static AppOutboxConsumer *prv_find_consumer_with_message(const AppOutboxMessage *message) {
  AppOutboxMessage *head = (AppOutboxMessage *)list_get_head((ListNode *)message);
  for (AppOutboxServiceTag tag = 0; tag < NumAppOutboxServiceTag; ++tag) {
    if (s_app_outbox_consumer[tag].head == head) {
      return &s_app_outbox_consumer[tag];
    }
  }
  return nullptr;
}

void prv_cleanup_pending_messages(AppOutboxConsumer *consumer, bool should_call_sent_handler) {
  AppOutboxMessage *message = consumer->head;
  consumer->head = nullptr;
  while (message) {
    if (should_call_sent_handler) {
      prv_schedule_sent_handler(message->sent_handler, message->cb_ctx,
                                AppOutboxStatusConsumerDoesNotExist);
    }

    AppOutboxMessage *next = (AppOutboxMessage *)message->node.next;
    message->node = (ListNode){};
    // A consumer that got the message frees it with app_outbox_service_consume_message()
    if (!message->with_consumer) {
      pbl_free(message);
    }
    message = next;
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Exported functions

void app_outbox_service_register(AppOutboxServiceTag tag, AppOutboxMessageHandler message_handler,
                                 PebbleTask consumer_task, size_t consumer_data_length) {
  prv_lock();
  {
    PBL_ASSERTN(!prv_consumer_for_tag(tag));
    AppOutboxConsumer *consumer = &s_app_outbox_consumer[tag];
    consumer->message_handler = message_handler;
    consumer->consumer_data_length = consumer_data_length;
    consumer->consumer_task = consumer_task;
  }
  prv_unlock();
}

void app_outbox_service_unregister(AppOutboxServiceTag service_tag) {
  prv_lock();
  {
    prv_cleanup_pending_messages(&s_app_outbox_consumer[service_tag],
                                 true /* should_call_sent_handler */);
    s_app_outbox_consumer[service_tag].message_handler = nullptr;
  }
  prv_unlock();
}

//! @note This executes on App Task
//! Should only get called through the syscall, sys_app_outbox_send
static void app_outbox_service_send(const uint8_t *data, size_t length,
                                    AppOutboxSentHandler sent_handler, void *cb_ctx) {
  AppOutboxStatus status = AppOutboxStatusSuccess;
  prv_lock();
  {
    AppOutboxServiceTag tag;
    const AppOutboxSenderDef *def = prv_find_def_and_tag_by_handler(sent_handler, &tag);
    AppOutboxConsumer *consumer = prv_consumer_for_tag(tag);
    if (!consumer) {
      status = AppOutboxStatusConsumerDoesNotExist;
      goto finally;
    }

    if (prv_num_pending_messages(consumer) >= def->max_pending_messages) {
      status = AppOutboxStatusOutOfResources;
      goto finally;
    }

    const size_t consumer_data_length = consumer->consumer_data_length;
    AppOutboxMessage *message =
        (AppOutboxMessage *)pbl_zalloc(sizeof(AppOutboxMessage) + consumer_data_length);
    if (!message) {
      status = AppOutboxStatusOutOfMemory;
      goto finally;
    }

    *message = (AppOutboxMessage){
      .data = data,
      .length = length,
      .sent_handler = sent_handler,
      .cb_ctx = cb_ctx,
    };

    consumer->head =
        (AppOutboxMessage *)list_prepend((ListNode *)consumer->head, (ListNode *)message);

    prv_schedule_consumer_message_handler(message);
  }
finally:
  if (AppOutboxStatusSuccess != status) {
    prv_schedule_sent_handler(sent_handler, cb_ctx, status);
  }
  prv_unlock();
}

bool app_outbox_service_is_message_cancelled(AppOutboxMessage *message) {
  prv_lock();
  bool cancelled = !prv_find_consumer_with_message(message);
  prv_unlock();
  return cancelled;
}

bool app_outbox_service_copy_message_data(AppOutboxMessage *message, size_t offset, size_t length,
                                          uint8_t *data_out) {
  prv_lock();
  const bool valid = prv_find_consumer_with_message(message) && (offset <= message->length) &&
                     (length <= message->length - offset);
  if (valid) {
    memcpy(data_out, message->data + offset, length);
  }
  prv_unlock();
  return valid;
}

void app_outbox_service_consume_message(AppOutboxMessage *message, AppOutboxStatus status) {
  prv_lock();
  {
    if (app_outbox_service_is_message_cancelled(message)) {
      // Don't call the sent_handler
      goto finally;
    }
    AppOutboxConsumer *consumer = prv_find_consumer_with_message(message);
    PBL_ASSERTN(consumer);
    list_remove(&message->node, (ListNode **)&consumer->head, nullptr);
    prv_schedule_sent_handler(message->sent_handler, message->cb_ctx, status);
  }
finally:
  pbl_free(message);
  prv_unlock();
}

void app_outbox_service_cleanup_all_pending_messages(void) {
  prv_lock();
  while (s_sent != nullptr) {
    ListNode *node = s_sent;
    list_remove(node, &s_sent, nullptr);
    prv_sent_free((struct prv_sent *)node);
  }
  for (AppOutboxServiceTag tag = 0; tag < NumAppOutboxServiceTag; ++tag) {
    AppOutboxConsumer *consumer = &s_app_outbox_consumer[tag];
    prv_cleanup_pending_messages(consumer, false /* should_call_sent_handler */);
  }
  prv_unlock();
}

void app_outbox_service_init(void) {
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Unit Test Interfaces

void app_outbox_service_deinit(void) {
  app_outbox_service_cleanup_all_pending_messages();
  memset(&s_app_outbox_consumer, 0, sizeof(s_app_outbox_consumer));
}

uint32_t app_outbox_service_max_pending_messages(AppOutboxServiceTag tag) {
  return s_app_outbox_sender_defs[tag].max_pending_messages;
}

uint32_t app_outbox_service_max_message_length(AppOutboxServiceTag tag) {
  return s_app_outbox_sender_defs[tag].max_length;
}
