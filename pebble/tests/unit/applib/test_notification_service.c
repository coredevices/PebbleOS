/* SPDX-FileCopyrightText: 2026 Eyal Leifenberg */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/applib/notification_service.h>
#include <pebble/applib/notification_service_private.h>
#include <pebble/services/notifications/notifications.h>

static NotificationServiceState s_state;
static struct pbl_wire_subscriber *s_subscribed_info;
static uint16_t s_count;
static uint16_t s_handler_count;
static unsigned int s_handler_calls;

NotificationServiceState *app_state_get_notification_service_state(void) {
  return &s_state;
}

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert_ptr_eq(subscriber->chan, &notification_chan);
  s_subscribed_info = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert_ptr_eq(subscriber, s_subscribed_info);
  s_subscribed_info = nullptr;
}

uint16_t sys_notification_service_get_count(void) {
  return s_count;
}

static void prv_handler(uint16_t count) {
  s_handler_count = count;
  s_handler_calls++;
}

static void prv_deliver(PebbleSysNotificationType type) {
  pbl_test_assert(s_subscribed_info);
  // The notifications service packs a sequence number with the type
  s_subscribed_info->fn((void *)(((uintptr_t)1 << 2) | type), s_subscribed_info->context);
}

PBL_TEST_SETUP(notification_service) {
  s_state = (NotificationServiceState){};
  s_subscribed_info = nullptr;
  s_count = 0;
  s_handler_count = 0;
  s_handler_calls = 0;
  notification_service_state_init(&s_state);
}

PBL_TEST_TEARDOWN(notification_service) {
}

PBL_TEST(notification_service, peek_returns_current_count) {
  s_count = 7;
  pbl_test_assert_eq(notification_service_peek_count(), 7);
}

PBL_TEST(notification_service, notifies_after_add_and_remove) {
  notification_service_subscribe(prv_handler);

  s_count = 3;
  prv_deliver(NotificationAdded);
  pbl_test_assert_eq(s_handler_calls, 1);
  pbl_test_assert_eq(s_handler_count, 3);

  s_count = 2;
  prv_deliver(NotificationRemoved);
  pbl_test_assert_eq(s_handler_calls, 2);
  pbl_test_assert_eq(s_handler_count, 2);
}

PBL_TEST(notification_service, notifies_after_dismissal) {
  notification_service_subscribe(prv_handler);

  s_count = 4;
  prv_deliver(NotificationActedUpon);
  pbl_test_assert_eq(s_handler_calls, 1);
  pbl_test_assert_eq(s_handler_count, 4);
}

PBL_TEST(notification_service, ignores_events_that_do_not_change_count) {
  notification_service_subscribe(prv_handler);

  prv_deliver(NotificationActionResult);
  pbl_test_assert_eq(s_handler_calls, 0);
}

PBL_TEST(notification_service, unsubscribe_stops_delivery) {
  notification_service_subscribe(prv_handler);
  notification_service_unsubscribe();

  pbl_test_assert_ptr_eq(s_subscribed_info, nullptr);
  pbl_test_assert_ptr_eq(s_state.handler, nullptr);
}
