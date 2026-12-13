/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/app_outbox.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscall/syscall.h>

static void prv_handle_event(PebbleEvent *e, void *unused) {
  const PebbleAppOutboxSentEvent *sent_event = &e->app_outbox_sent;
  sent_event->sent_handler(sent_event->status, sent_event->cb_ctx);
}

void app_outbox_send(const uint8_t *data, size_t length, AppOutboxSentHandler sent_handler,
                     void *cb_ctx) {
  sys_app_outbox_send(data, length, sent_handler, cb_ctx);
}

void app_outbox_init(void) {
  EventServiceInfo *info = app_state_get_app_outbox_subscription_info();
  *info = (EventServiceInfo){
    .type = PEBBLE_APP_OUTBOX_SENT_EVENT,
    .handler = prv_handle_event,
  };
  event_service_client_subscribe(info);
}
