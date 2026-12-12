/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/app_outbox.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/syscall/syscall.h>

void app_outbox__sent(void *token) {
  AppOutboxSentHandler sent_handler;
  void *cb_ctx;
  AppOutboxStatus status;
  if (sys_app_outbox_take_sent(token, &sent_handler, &cb_ctx, &status)) {
    sent_handler(status, cb_ctx);
  }
}

void app_outbox_send(const uint8_t *data, size_t length, AppOutboxSentHandler sent_handler,
                     void *cb_ctx) {
  sys_app_outbox_send(data, length, sent_handler, cb_ctx);
}
