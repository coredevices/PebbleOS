/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/send.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/applib/app_message/app_message_internal.h>
#include <pebble/applib/app_outbox.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/app_message/app_message_sender.h>
#include <pebble/services/app_session.h>
#include <pebble/system/panic.h>

PBL_LOG_MODULE_DEFINE(service_app_message, CONFIG_SERVICE_APP_MESSAGE_LOG_LEVEL);

#define FAST_LINK_TIMEOUT_S 10

static struct pbl_bt_responsiveness_req s_response_time_req;

// -------------------------------------------------------------------------------------------------
// Misc helpers:

static void prv_request_fast_connection(struct pbl_pp_session *session) {
  // TODO: use a heuristic to decide whether to put the connection in fast mode
  pbl_pp_session_set_responsiveness(session, &s_response_time_req, PBL_BT_RESPONSE_TIME_MIN,
                                    FAST_LINK_TIMEOUT_S);
}

static AppOutboxMessage *prv_outbox_message_from_app_message_send_job(
    AppMessageSendJob *app_message_send_job) {
  const size_t offset = offsetof(AppOutboxMessage, consumer_data);
  return (AppOutboxMessage *)(((uint8_t *)app_message_send_job) - offset);
}

static AppOutboxMessage *prv_outbox_message_from_send_job(struct pbl_pp_send_job *send_job) {
  return prv_outbox_message_from_app_message_send_job((AppMessageSendJob *)send_job);
}

// -------------------------------------------------------------------------------------------------
// Interfaces towards Send Queue:

static size_t prv_get_length(AppMessageSendJob *app_message_send_job) {
  AppOutboxMessage *outbox_message =
      prv_outbox_message_from_app_message_send_job(app_message_send_job);
  return (outbox_message->length - offsetof(AppMessageAppOutboxData, payload) +
          sizeof(struct pbl_pp_header) - app_message_send_job->consumed_length);
}

static bool prv_is_header_consumed_for_offset(uint32_t offset) {
  return (offset >= sizeof(struct pbl_pp_header));
}

//! @param offset Offset into the message, header included, which must be past the header.
static void prv_copy_payload(AppMessageSendJob *app_message_send_job, uint32_t offset,
                             size_t length, uint8_t *data_out) {
  AppOutboxMessage *outbox_message =
      prv_outbox_message_from_app_message_send_job(app_message_send_job);
  const size_t data_offset =
      offsetof(AppMessageAppOutboxData, payload) + offset - sizeof(struct pbl_pp_header);

  // The payload is in app memory, which is reused once the app quits and the message is cancelled.
  // Send zeroes instead then.
  // Note: we could consider removing messages from the send queue that have not been started to
  // get sent out at all. This requires the send queue to keep track of what has started and
  // what not, and requires transports to tell the send queue what it has in flight so far.
  if (!app_outbox_service_copy_message_data(outbox_message, data_offset, length, data_out)) {
    memset(data_out, 0, length);
  }
}

static size_t prv_send_job_impl_get_length(const struct pbl_pp_send_job *send_job) {
  return prv_get_length((AppMessageSendJob *)send_job);
}

static size_t prv_send_job_impl_copy(const struct pbl_pp_send_job *send_job, size_t start_offset,
                                     size_t length, uint8_t *data_out) {
  AppMessageSendJob *app_message_send_job = (AppMessageSendJob *)send_job;
  prv_request_fast_connection(app_message_send_job->session);

  const size_t length_available = prv_get_length(app_message_send_job);
  const size_t length_after_offset = (length_available - start_offset);
  const size_t length_to_copy = PBL_MIN(length_after_offset, length);

  uint32_t offset = app_message_send_job->consumed_length + start_offset;
  size_t length_remaining = length_to_copy;
  if (!prv_is_header_consumed_for_offset(offset)) {
    const size_t part_length = PBL_MIN(sizeof(struct pbl_pp_header) - offset, length_remaining);
    memcpy(data_out, (const uint8_t *)&app_message_send_job->header + offset, part_length);
    data_out += part_length;
    offset += part_length;
    length_remaining -= part_length;
  }
  if (length_remaining) {
    prv_copy_payload(app_message_send_job, offset, length_remaining, data_out);
  }

  return length_to_copy;
}

static size_t prv_send_job_impl_get_read_pointer(const struct pbl_pp_send_job *send_job,
                                                 const uint8_t **data_out) {
  AppMessageSendJob *app_message_send_job = (AppMessageSendJob *)send_job;
  prv_request_fast_connection(app_message_send_job->session);

  const uint32_t offset = app_message_send_job->consumed_length;
  if (!prv_is_header_consumed_for_offset(offset)) {
    *data_out = (const uint8_t *)&app_message_send_job->header + offset;
    return sizeof(struct pbl_pp_header) - offset;
  }

  // The read pointer outlives any lock, so hand out a copy rather than app memory
  const size_t length =
      PBL_MIN(prv_get_length(app_message_send_job), sizeof(app_message_send_job->payload_peek));
  prv_copy_payload(app_message_send_job, offset, length, app_message_send_job->payload_peek);
  *data_out = app_message_send_job->payload_peek;
  return length;
}

static void prv_send_job_impl_consume(const struct pbl_pp_send_job *send_job, size_t length) {
  AppMessageSendJob *app_message_send_job = (AppMessageSendJob *)send_job;
  app_message_send_job->consumed_length += length;
}

static void prv_send_job_impl_free(struct pbl_pp_send_job *send_job) {
  AppMessageSendJob *app_message_send_job = (AppMessageSendJob *)send_job;
  AppOutboxMessage *outbox_message = prv_outbox_message_from_send_job(send_job);
  const bool is_completed = (0 == prv_get_length(app_message_send_job));
  if (is_completed) {
    const AppInstallId app_id = app_manager_get_current_app_id();
    app_install_mark_prioritized(app_id, true /* can_expire */);
    PBL_ANALYTICS_ADD(app_message_sent_count, 1);
  }
  // The outbox_message is owned by app_outbox_service, calling consume will free it as well:
  const AppOutboxStatus status = (const AppOutboxStatus)(
      is_completed ? AppMessageSenderErrorSuccess : AppMessageSenderErrorDisconnected);
  app_outbox_service_consume_message(outbox_message, status);
}

PBL_T_STATIC const struct pbl_pp_send_job_api s_app_message_send_job_impl = {
  .get_length = prv_send_job_impl_get_length,
  .copy = prv_send_job_impl_copy,
  .get_read_pointer = prv_send_job_impl_get_read_pointer,
  .consume = prv_send_job_impl_consume,
  .free = prv_send_job_impl_free,
};

// -------------------------------------------------------------------------------------------------
// Interfaces towards App Outbox service:

static bool prv_is_endpoint_allowed(uint16_t endpoint_id) {
  return (endpoint_id == APP_MESSAGE_ENDPOINT_ID);
}

static AppMessageSenderError prv_sanity_check_msg_and_fill_header(const AppOutboxMessage *message) {
  if (message->length < (sizeof(AppMessageAppOutboxData) + 1 /* Prohibit zero length PP msg */)) {
    return AppMessageSenderErrorDataTooShort;
  }

  const AppMessageAppOutboxData *outbox_data = (const AppMessageAppOutboxData *)message->data;

  const uint16_t endpoint_id = outbox_data->endpoint_id;
  if (!prv_is_endpoint_allowed(endpoint_id)) {
    return AppMessageSenderErrorEndpointDisallowed;
  }

  const size_t pp_payload_length = (message->length - offsetof(AppMessageAppOutboxData, payload));
  AppMessageSendJob *app_message_send_job = (AppMessageSendJob *)message->consumer_data;
  app_message_send_job->header = (const struct pbl_pp_header){
    .endpoint_id = pbl_cpu_to_be16(endpoint_id),
    .length = pbl_cpu_to_be16(pp_payload_length),
  };

  return AppMessageSenderErrorSuccess;
}

static void prv_handle_outbox_message(AppOutboxMessage *message) {
  // The message stays pending until its app is cleaned up
  if (launcher_panic_get_current_error()) {
    return;
  }

  AppMessageSendJob *app_message_send_job = (AppMessageSendJob *)message->consumer_data;
  *app_message_send_job = (const AppMessageSendJob){
    .send_queue_job =
        {
          .api = &s_app_message_send_job_impl,
        },
    .consumed_length = 0,
  };

  const AppMessageSenderError err = prv_sanity_check_msg_and_fill_header(message);
  if (AppMessageSenderErrorSuccess != err) {
    PBL_LOG_ERR("Outbound app message corrupted %u", err);
    app_outbox_service_consume_message(message, (AppOutboxStatus)err);
    return;
  }

  const AppMessageAppOutboxData *outbox_data = (const AppMessageAppOutboxData *)message->data;

  app_message_send_job->session = outbox_data->session;
  app_session_sanitize(&app_message_send_job->session);
  if (!app_message_send_job->session) {
    // Most likely disconnected in the mean time, don't spam our logs about this
    app_outbox_service_consume_message(message, (AppOutboxStatus)AppMessageSenderErrorDisconnected);
    return;
  }

  prv_request_fast_connection(app_message_send_job->session);
  pbl_pp_send_job_submit(app_message_send_job->session,
                         (struct pbl_pp_send_job **)&app_message_send_job);
}

// -------------------------------------------------------------------------------------------------

void app_message_sender_init(void) {
  const size_t consumer_data_size = sizeof(AppMessageSendJob);
  // Make prv_handle_outbox_message() execute on Main:
  app_outbox_service_register(AppOutboxServiceTagAppMessageSender, prv_handle_outbox_message,
                              PebbleTask_Main, consumer_data_size);
}
