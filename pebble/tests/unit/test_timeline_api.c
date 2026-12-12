/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/phone_call_util.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/item.h>
#include <pebble/services/timeline/timeline.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_rtc.h>
#include <stubs_app_install_manager.h>

// Stubs
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pfs.h>
#include <fake_spi_flash.h>

int blob_db_delete(BlobDBId db_id, const uint8_t *key, int key_len) {
  return pin_db_delete(key, key_len);
}

void ancs_notifications_enable_bulk_action_mode(bool enable) {
  return;
}

bool ancs_notifications_is_bulk_action_mode_enabled(void) {
  return false;
}

int reminder_db_delete_with_parent(const TimelineItemId *id) {
  return 0;
}

void timeline_action_endpoint_invoke_action(const Uuid *id, uint8_t action_id,
                                            AttributeList *attributes) {
}

const PebbleProcessMd *timeline_get_app_info(void) {
  return nullptr;
}

void main_work_call(void *data) {
}

void timeline_pin_window_push_modal(TimelineItem *item) {
}

PebblePhoneCaller *phone_call_util_create_caller(const char *number, const char *name) {
  return nullptr;
}

void ancs_perform_action(uint32_t notification_uid, uint8_t action_id) {
}

void notifications_handle_notification_action_result(
    PebbleSysNotificationActionResult *action_result) {
}

void notification_storage_set_status(const Uuid *id, uint8_t status) {
}

void calendar_handle_pin_change(void) {
}

void notifications_handle_notification_acted_upon(Uuid *notification_id) {
  return;
}

void notifications_handle_notification_removed(Uuid *notification_id) {
  return;
}

// Setup
/////////////////////////

PBL_TEST_SETUP(timeline_api) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pin_db_init();
}

// Tests
///////////////////////////
PBL_TEST(timeline_api, item) {
  TimelineItem *item = timeline_item_create_with_attributes(30, 0, TimelineItemTypePin,
                                                            LayoutIdTest, nullptr, nullptr);

  pbl_test_assert_eq(item->header.layout, LayoutIdTest);
  pbl_test_assert_eq(item->header.timestamp, 30);
  timeline_item_destroy(item);
}

PBL_TEST(timeline_api, pin_two_items) {
  TimelineItem *item1 = timeline_item_create_with_attributes(30, 0, TimelineItemTypePin,
                                                             LayoutIdTest, nullptr, nullptr);
  fake_rtc_increment_ticks(1);
  TimelineItem *item2 = timeline_item_create_with_attributes(40, 0, TimelineItemTypePin,
                                                             LayoutIdTest, nullptr, nullptr);
  Uuid id1 = item1->header.id;
  Uuid id2 = item2->header.id;

  pbl_test_assert(timeline_add(item1));
  pbl_test_assert(timeline_add(item2));

  TimelineItem item_temp = {};
  pbl_test_assert_eq(pin_db_get(&id1, &item_temp), 0);
  pbl_test_assert(uuid_equal(&item1->header.id, &item_temp.header.id));
  pbl_test_assert_eq(pin_db_get(&id2, &item_temp), 0);
  pbl_test_assert(uuid_equal(&item2->header.id, &item_temp.header.id));

  timeline_item_destroy(item1);
  timeline_item_destroy(item2);
}

PBL_TEST(timeline_api, item_attributes) {
  AttributeList list = {};
  attribute_list_add_cstring(&list, AttributeIdTitle, "title");
  attribute_list_add_cstring(&list, AttributeIdSubtitle, "subtitle");
  TimelineItem *item =
      timeline_item_create_with_attributes(0, 0, TimelineItemTypePin, LayoutIdTest, &list, nullptr);
  attribute_list_destroy_list(&list);

  pbl_test_assert_str_eq(attribute_get_string(&item->attr_list, AttributeIdTitle, "none"), "title");
  pbl_test_assert_str_eq(attribute_get_string(&item->attr_list, AttributeIdSubtitle, "none"),
                         "subtitle");
  timeline_item_destroy(item);
}

PBL_TEST(timeline_api, item_pin_to_timeline) {
  TimelineItem *item = timeline_item_create_with_attributes(0, 0, TimelineItemTypePin, LayoutIdTest,
                                                            nullptr, nullptr);
  Uuid id = item->header.id;
  pbl_test_assert(!timeline_exists(&id));

  pbl_test_assert(timeline_add(item));
  timeline_item_destroy(item);
  pbl_test_assert(timeline_exists(&id));

  TimelineItem item_temp;
  pbl_test_assert_eq(pin_db_get(&id, &item_temp), 0);
  pbl_test_assert(uuid_equal(&id, &item_temp.header.id));

  pbl_test_assert(timeline_remove(&id));
  pbl_test_assert(!timeline_exists(&id));
  pbl_test_assert_eq(pin_db_get(&id, &item_temp), -ENOENT);
}

PBL_TEST(timeline_api, item_attributes_pin_to_timeline) {
  AttributeList list = {};
  attribute_list_add_cstring(&list, AttributeIdTitle, "title");
  attribute_list_add_cstring(&list, AttributeIdSubtitle, "subtitle");
  TimelineItem *item =
      timeline_item_create_with_attributes(0, 0, TimelineItemTypePin, LayoutIdTest, &list, nullptr);
  attribute_list_destroy_list(&list);
  Uuid id = item->header.id;
  pbl_test_assert(!timeline_exists(&id));
  pbl_test_assert_str_eq(attribute_get_string(&item->attr_list, AttributeIdTitle, "none"), "title");
  pbl_test_assert_str_eq(attribute_get_string(&item->attr_list, AttributeIdSubtitle, "none"),
                         "subtitle");

  pbl_test_assert(timeline_add(item));
  timeline_item_destroy(item);

  pbl_test_assert(timeline_exists(&id));
  TimelineItem item_temp;
  pbl_test_assert_eq(pin_db_get(&id, &item_temp), 0);
  pbl_test_assert(uuid_equal(&id, &item_temp.header.id));
  pbl_test_assert_str_eq(attribute_get_string(&item_temp.attr_list, AttributeIdTitle, "none"),
                         "title");
  pbl_test_assert_str_eq(attribute_get_string(&item_temp.attr_list, AttributeIdSubtitle, "none"),
                         "subtitle");

  pbl_test_assert(timeline_remove(&id));
  pbl_test_assert(!timeline_exists(&id));
  pbl_test_assert_eq(pin_db_get(&id, &item_temp), -ENOENT);
}
