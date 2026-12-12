/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <pbl_test.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>

// More changes than are kept, and than a task may have queued
#define BURST 40

static void *s_published;
static int s_init_count;
static TimelineItem s_stored;
static int s_store_count;

void notification_storage_init(void) {
  s_init_count++;
}

void notification_storage_store(TimelineItem *notification) {
  s_stored = *notification;
  s_store_count++;
}

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_test_assert_ptr_eq(chan, &notification_chan);
  s_published = data;
}

static Uuid prv_id(uint8_t n) {
  Uuid id;
  memset(&id, n, sizeof(id));
  return id;
}

static void *prv_added(uint8_t n) {
  Uuid id = prv_id(n);
  s_published = nullptr;
  notifications_handle_notification_added(&id);
  pbl_test_assert(s_published != nullptr);
  return s_published;
}

static void *prv_action_result(PebbleSysNotificationActionResult *action_result) {
  s_published = nullptr;
  notifications_handle_notification_action_result(action_result);
  pbl_test_assert(s_published != nullptr);
  return s_published;
}

static void prv_burst(void *burst[BURST]) {
  for (int i = 0; i < BURST; i++) {
    burst[i] = prv_added(i);
  }
}

PBL_TEST_SETUP(notifications) {
  stub_pebble_tasks_set_current(PebbleTask_Main);
  s_init_count = 0;
  s_store_count = 0;
  s_stored = (TimelineItem){};
}

PBL_TEST(notifications, init_opens_the_storage) {
  notifications_init();
  pbl_test_assert_eq(s_init_count, 1);
}

PBL_TEST(notifications, add_stores_and_announces) {
  const Uuid id = prv_id(0x3c);
  TimelineItem item = {.header = {.id = id, .timestamp = 1234}};

  s_published = nullptr;
  notifications_add_notification(&item);

  pbl_test_assert_eq(s_store_count, 1);
  pbl_test_assert_mem_eq(&s_stored.header.id, &id, sizeof(id));
  pbl_test_assert_eq(s_stored.header.timestamp, 1234);

  // The change holds a copy of the id, the item may go away
  item = (TimelineItem){};
  PebbleSysNotificationEvent event;
  pbl_test_assert(notifications_get_event(s_published, &event));
  pbl_test_assert_eq(event.type, NotificationAdded);
  pbl_test_assert_mem_eq(&event.notification_id, &id, sizeof(id));
}

PBL_TEST(notifications, change_is_copied) {
  Uuid id = prv_id(0xa5);

  s_published = nullptr;
  notifications_handle_notification_removed(&id);
  void *removed = s_published;
  notifications_handle_notification_acted_upon(&id);
  void *acted_upon = s_published;
  void *added = prv_added(0x5a);
  pbl_test_assert(removed != acted_upon);

  pbl_test_assert_eq(notifications_get_event_type(removed), NotificationRemoved);
  pbl_test_assert_eq(notifications_get_event_type(acted_upon), NotificationActedUpon);
  pbl_test_assert_eq(notifications_get_event_type(added), NotificationAdded);

  PebbleSysNotificationEvent event;
  pbl_test_assert(notifications_get_event(removed, &event));
  pbl_test_assert(!event.lost);
  pbl_test_assert_eq(event.type, NotificationRemoved);
  pbl_test_assert_mem_eq(&event.notification_id, &id, sizeof(id));

  pbl_test_assert(notifications_get_event(acted_upon, &event));
  pbl_test_assert(!event.lost);
  pbl_test_assert_eq(event.type, NotificationActedUpon);
  pbl_test_assert_mem_eq(&event.notification_id, &id, sizeof(id));

  id = prv_id(0x5a);
  pbl_test_assert(notifications_get_event(added, &event));
  pbl_test_assert(!event.lost);
  pbl_test_assert_eq(event.type, NotificationAdded);
  pbl_test_assert_mem_eq(&event.notification_id, &id, sizeof(id));
}

PBL_TEST(notifications, replaced_change_is_lost_once) {
  void *lost = prv_added(0xff);
  void *burst[BURST];
  prv_burst(burst);

  PebbleSysNotificationEvent event;
  memset(&event, 0xff, sizeof(event));
  pbl_test_assert(notifications_get_event(lost, &event));
  pbl_test_assert(event.lost);
  pbl_test_assert_eq(event.type, NotificationAdded);

  // Every subscriber of the task is told
  pbl_test_assert(notifications_get_event(lost, &event));
  pbl_test_assert(event.lost);

  // The changes made by then need no other notice, kept or not
  int kept = 0;
  for (int i = 0; i < BURST; i++) {
    if (notifications_get_event(burst[i], &event)) {
      const Uuid id = prv_id(i);
      pbl_test_assert(!event.lost);
      pbl_test_assert_mem_eq(&event.notification_id, &id, sizeof(id));
      kept++;
    } else {
      pbl_test_assert_eq(kept, 0);
    }
  }
  pbl_test_assert_gt(kept, 0);
  pbl_test_assert_lt(kept, BURST);

  // Changes lost later are told again
  lost = prv_added(0xff);
  prv_burst(burst);
  pbl_test_assert(notifications_get_event(lost, &event));
  pbl_test_assert(event.lost);
  pbl_test_assert(!notifications_get_event(burst[0], &event));
}

PBL_TEST(notifications, each_task_is_told_of_lost_changes) {
  void *lost = prv_added(0xff);
  void *burst[BURST];
  prv_burst(burst);

  PebbleSysNotificationEvent event;
  pbl_test_assert(notifications_get_event(lost, &event));
  pbl_test_assert(event.lost);
  pbl_test_assert(!notifications_get_event(burst[0], &event));

  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(notifications_get_event(lost, &event));
  pbl_test_assert(event.lost);
  pbl_test_assert(!notifications_get_event(burst[0], &event));
  pbl_test_assert(notifications_get_event(burst[BURST - 1], &event));
  pbl_test_assert(!event.lost);
}

PBL_TEST(notifications, action_result_is_freed_when_replaced) {
  PebbleSysNotificationActionResult *action_result = pbl_zalloc_check(sizeof(*action_result));
  void *data = prv_action_result(action_result);
  pbl_test_assert_eq(notifications_get_event_type(data), NotificationActionResult);
  pbl_test_assert(fake_pbl_malloc_contains(action_result));

  void *burst[BURST];
  prv_burst(burst);
  pbl_test_assert(!fake_pbl_malloc_contains(action_result));
}

PBL_TEST(notifications, action_result_is_kept_while_referenced) {
  PebbleSysNotificationActionResult *action_result = pbl_zalloc_check(sizeof(*action_result));
  action_result->type = ActionResultTypeChaining;
  void *data = prv_action_result(action_result);

  PebbleSysNotificationEvent first;
  PebbleSysNotificationEvent second;
  pbl_test_assert(notifications_get_event(data, &first));
  pbl_test_assert(notifications_get_event(data, &second));
  pbl_test_assert(!first.lost);
  pbl_test_assert_eq(first.type, NotificationActionResult);
  pbl_test_assert_ptr_eq(first.action_result, action_result);
  pbl_test_assert_ptr_eq(second.action_result, action_result);

  void *burst[BURST];
  prv_burst(burst);
  pbl_test_assert(fake_pbl_malloc_contains(action_result));
  pbl_test_assert_eq(action_result->type, ActionResultTypeChaining);

  notifications_put_event(&first);
  pbl_test_assert(fake_pbl_malloc_contains(action_result));
  notifications_put_event(&second);
  pbl_test_assert(!fake_pbl_malloc_contains(action_result));
}

PBL_TEST(notifications, action_without_result) {
  void *data = prv_action_result(nullptr);

  PebbleSysNotificationEvent event;
  pbl_test_assert(notifications_get_event(data, &event));
  pbl_test_assert(!event.lost);
  pbl_test_assert_eq(event.type, NotificationActionResult);
  pbl_test_assert(event.action_result == nullptr);
  notifications_put_event(&event);
}

PBL_TEST(notifications, replaced_action_result_is_got_without_result) {
  void *first = prv_action_result(pbl_zalloc_check(sizeof(PebbleSysNotificationActionResult)));
  void *second = prv_action_result(pbl_zalloc_check(sizeof(PebbleSysNotificationActionResult)));
  void *burst[BURST];
  prv_burst(burst);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);

  PebbleSysNotificationEvent event;
  pbl_test_assert(notifications_get_event(first, &event));
  pbl_test_assert(event.lost);
  pbl_test_assert_eq(event.type, NotificationActionResult);
  pbl_test_assert(event.action_result == nullptr);
  notifications_put_event(&event);

  // Not lost again, but whoever waits for it is still told
  pbl_test_assert(notifications_get_event(second, &event));
  pbl_test_assert(!event.lost);
  pbl_test_assert_eq(event.type, NotificationActionResult);
  pbl_test_assert(event.action_result == nullptr);
  pbl_test_assert(!notifications_get_event(burst[0], &event));
}
