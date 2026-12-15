/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/util/list.h>

#include <pebble/applib/app_outbox.h>
#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_app_outbox_service App outbox service
 * @ingroup services
 * @brief Passes variable-length messages from an app buffer to a kernel service.
 *
 * Apps send with app_outbox_send(). The data is read directly from the app's buffer and the
 * transfer is asynchronous: once the receiving kernel service consumes the message, the sender's
 * sent handler runs on the app task with a simple status. Only a hard-coded set of sent handlers
 * is permitted, each mapping to one service tag, to prevent abuse by misbehaving apps. If no
 * consumer is registered for the tag, the sent handler is called right away with a failure.
 * Several messages may be pending at once. Cancelling a message already added is not supported.
 * @{
 */

/** @brief Identifies a kernel consumer and the sent handler permitted for it. */
typedef enum {
  /** Invalid tag. */
  AppOutboxServiceTagInvalid = -1,
  /** App message sender. */
  AppOutboxServiceTagAppMessageSender,
#ifdef UNITTEST
  /** Unit tests. */
  AppOutboxServiceTagUnitTest,
#endif
  /** Number of tags. */
  NumAppOutboxServiceTag,
} AppOutboxServiceTag;

/** @brief Initialize the service, once at boot. */
void app_outbox_service_init(void);

/**
 * @brief Drop all pending messages.
 *
 * Called by the app manager when an app terminates. The sent handlers are not called. Messages
 * their consumer has not got yet are freed, the others once their consumers call
 * app_outbox_service_consume_message().
 */
void app_outbox_service_cleanup_all_pending_messages(void);

/** @brief Message sent by an app, as seen by the consuming kernel service. */
typedef struct {
  /** List node, for internal use. */
  ListNode node;

  /** Whether the consumer got the message, for internal use. */
  bool with_consumer;

  /**
   * Message data. It resides in app memory, so its contents must be checked carefully.
   */
  const uint8_t *data;

  /** Length of @ref data in bytes. */
  size_t length;

  /** Called on the app task when the message is consumed. */
  AppOutboxSentHandler sent_handler;
  /** Context passed to @ref sent_handler. */
  void *cb_ctx;

  /**
   * Zero-initialized space of the size given to app_outbox_service_register(), for the consumer
   * to keep the state it needs to process the message.
   */
  uint8_t consumer_data[];
} AppOutboxMessage;

/**
 * @brief Called on the consumer task when a message is added.
 *
 * Only @ref AppOutboxMessage::consumer_data may be modified by the handler.
 *
 * @param message Added message.
 */
typedef void (*AppOutboxMessageHandler)(AppOutboxMessage *message);

/**
 * @brief Check whether a message was cancelled.
 *
 * A message is cancelled when its consumer unregisters or the app terminates.
 * app_outbox_service_consume_message() must still be called on a cancelled message to free it,
 * if the consumer got it.
 *
 * @param message Message to check.
 * @return true if the message was cancelled.
 */
bool app_outbox_service_is_message_cancelled(AppOutboxMessage *message);

/**
 * @brief Copy data of a message, unless it was cancelled.
 *
 * The data is in the sender's memory, which can be reused once the message is cancelled, so it is
 * copied under the lock that cancelling takes.
 *
 * @param message Message.
 * @param offset Offset into the message's data.
 * @param length Number of bytes to copy.
 * @param[out] data_out Destination.
 * @return true if copied, false if the message was cancelled or the range is out of its data.
 */
bool app_outbox_service_copy_message_data(AppOutboxMessage *message, size_t offset, size_t length,
                                          uint8_t *data_out);

/**
 * @brief Register the consumer of a tag.
 *
 * Only one consumer per tag is allowed.
 *
 * @param service_tag Tag to consume.
 * @param message_handler Called when a message is added.
 * @param consumer_task Task on which @p message_handler runs.
 * @param consumer_data_size Bytes allocated in each message for
 *                           @ref AppOutboxMessage::consumer_data.
 */
void app_outbox_service_register(AppOutboxServiceTag service_tag,
                                 AppOutboxMessageHandler message_handler, PebbleTask consumer_task,
                                 size_t consumer_data_size);

/**
 * @brief Finish processing a message and free it.
 *
 * Schedules the sender's sent handler on the app task, unless the message was cancelled.
 *
 * @param message Message to consume; invalid once this returns.
 * @param status Status reported to the sent handler.
 */
void app_outbox_service_consume_message(AppOutboxMessage *message, AppOutboxStatus status);

/**
 * @brief Unregister the consumer of a tag.
 *
 * The sent handlers of all pending messages are called with
 * @c AppOutboxStatusConsumerDoesNotExist.
 *
 * @param service_tag Tag to unregister.
 */
void app_outbox_service_unregister(AppOutboxServiceTag service_tag);

/**
 * @brief Queue a message from the app to the consumer of its sent handler.
 *
 * Runs on the app task. When the message cannot be queued, the sent handler is scheduled with the
 * failure status instead.
 *
 * @param data Message data, in app memory.
 * @param length Length of @p data in bytes.
 * @param sent_handler Sent handler, which selects the consumer.
 * @param cb_ctx Context passed to @p sent_handler.
 * @return 0 if queued or reported to @p sent_handler, -EPERM if @p sent_handler is not permitted,
 *         -EMSGSIZE if @p length exceeds the limit of @p sent_handler.
 */
int app_outbox_service_send(const uint8_t *data, size_t length, AppOutboxSentHandler sent_handler,
                            void *cb_ctx);

/**
 * @brief Take the result of a sent message, as the app runs its sent handler.
 *
 * @param token Token the result was posted with.
 * @param[out] sent_handler Sent handler of the message.
 * @param[out] cb_ctx Context of the sent handler.
 * @param[out] status Status of the message.
 * @return false if @p token is not a pending result.
 */
bool app_outbox_service_take_sent(void *token, AppOutboxSentHandler *sent_handler, void **cb_ctx,
                                  AppOutboxStatus *status);

/** @} */
