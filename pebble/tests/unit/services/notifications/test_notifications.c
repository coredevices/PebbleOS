/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <fake_events.h>
#include <pbl_test.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>

typedef void (*RewriteCallback)(TimelineItem *notification, SerializedTimelineItemHeader *header,
                                void *data);

static int s_init_count;
static TimelineItem s_stored;
static int s_store_count;
static TimelineItem s_rewrite_item;
static SerializedTimelineItemHeader s_rewrite_header;
static int s_rewrite_count;

void notification_storage_init(void) {
  s_init_count++;
}

void notification_storage_store(TimelineItem *notification) {
  s_stored = *notification;
  s_store_count++;
}

// One notification stored, at 10000.
void notification_storage_rewrite(RewriteCallback iter_callback, void *data) {
  s_rewrite_item = (TimelineItem){.header = {.timestamp = 10000}};
  s_rewrite_header = (SerializedTimelineItemHeader){.common = {.timestamp = 10000}};
  iter_callback(&s_rewrite_item, &s_rewrite_header, data);
  s_rewrite_count++;
}

#define MAX_EVENTS 4
static PebbleEvent s_events[MAX_EVENTS];
static int s_event_count;

static void prv_event_cb(PebbleEvent *event) {
  pbl_test_assert_lt(s_event_count, MAX_EVENTS);
  s_events[s_event_count++] = *event;
}

static const Uuid s_id = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                          0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10};

PBL_TEST_SETUP(notifications) {
  fake_event_init();
  fake_event_set_callback(prv_event_cb);
  s_event_count = 0;
  s_init_count = 0;
  s_store_count = 0;
  s_stored = (TimelineItem){};
  s_rewrite_count = 0;
}

PBL_TEST_TEARDOWN(notifications) {
  fake_event_set_callback(nullptr);
}

PBL_TEST(notifications, init_opens_the_storage) {
  notifications_init();
  pbl_test_assert_eq(s_init_count, 1);
}

PBL_TEST(notifications, add_stores_and_announces_a_copy_of_the_id) {
  TimelineItem item = {.header = {.id = s_id, .timestamp = 1234}};

  notifications_add_notification(&item);

  pbl_test_assert_eq(s_store_count, 1);
  pbl_test_assert_mem_eq(&s_stored.header.id, &s_id, sizeof(Uuid));
  pbl_test_assert_eq(s_stored.header.timestamp, 1234);

  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert_eq(s_events[0].type, PEBBLE_SYS_NOTIFICATION_EVENT);
  pbl_test_assert_eq(s_events[0].sys_notification.type, NotificationAdded);
  // The event owns a copy, the item may go away.
  pbl_test_assert(s_events[0].sys_notification.notification_id != &item.header.id);
  pbl_test_assert_mem_eq(s_events[0].sys_notification.notification_id, &s_id, sizeof(Uuid));
  free(s_events[0].sys_notification.notification_id);
}

PBL_TEST(notifications, added_passes_the_id_on) {
  Uuid id = s_id;

  notifications_handle_notification_added(&id);

  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert_eq(s_events[0].sys_notification.type, NotificationAdded);
  pbl_test_assert_ptr_eq(s_events[0].sys_notification.notification_id, &id);
}

PBL_TEST(notifications, removed_announces_a_copy_of_the_id) {
  Uuid id = s_id;

  notifications_handle_notification_removed(&id);

  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert_eq(s_events[0].type, PEBBLE_SYS_NOTIFICATION_EVENT);
  pbl_test_assert_eq(s_events[0].sys_notification.type, NotificationRemoved);
  pbl_test_assert(s_events[0].sys_notification.notification_id != &id);
  pbl_test_assert_mem_eq(s_events[0].sys_notification.notification_id, &s_id, sizeof(Uuid));
  free(s_events[0].sys_notification.notification_id);
}

PBL_TEST(notifications, acted_upon_passes_the_id_on) {
  Uuid id = s_id;

  notifications_handle_notification_acted_upon(&id);

  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert_eq(s_events[0].type, PEBBLE_SYS_NOTIFICATION_EVENT);
  pbl_test_assert_eq(s_events[0].sys_notification.type, NotificationActedUpon);
  pbl_test_assert_ptr_eq(s_events[0].sys_notification.notification_id, &id);
}

PBL_TEST(notifications, action_result_passes_the_result_on) {
  PebbleSysNotificationActionResult result = {.id = s_id, .type = ActionResultTypeSuccess};

  notifications_handle_notification_action_result(&result);

  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert_eq(s_events[0].type, PEBBLE_SYS_NOTIFICATION_EVENT);
  pbl_test_assert_eq(s_events[0].sys_notification.type, NotificationActionResult);
  pbl_test_assert_ptr_eq(s_events[0].sys_notification.action_result, &result);
}

PBL_TEST(notifications, migrate_timezone_shifts_every_timestamp) {
  notifications_migrate_timezone(3600);
  pbl_test_assert_eq(s_rewrite_count, 1);
  pbl_test_assert_eq(s_rewrite_header.common.timestamp, 10000 - 3600);
  pbl_test_assert_eq(s_rewrite_item.header.timestamp, 10000 - 3600);

  notifications_migrate_timezone(-1800);
  pbl_test_assert_eq(s_rewrite_count, 2);
  pbl_test_assert_eq(s_rewrite_header.common.timestamp, 10000 + 1800);
  pbl_test_assert_eq(s_rewrite_item.header.timestamp, 10000 + 1800);
}
