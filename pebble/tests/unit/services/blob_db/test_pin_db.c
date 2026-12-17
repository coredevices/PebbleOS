/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/timeline/timeline.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_settings.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////////////////////////////////

const char *timeline_get_private_data_source(Uuid *parent_id) {
  return nullptr;
}

static TimelineItem item1 = {
  .header = {
    .id =
        {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
         0xb4},
    .parent_id =
        {0xff, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
         0x01},
    .timestamp = 1,
    .duration = 0,
    .type = TimelineItemTypePin,
    .layout = LayoutIdTest,
    // don't care about the rest
  }
};

static TimelineItem item2 = {
  .header = {
    .id =
        {0x55, 0xcb, 0x7c, 0x75, 0x8a, 0x35, 0x44, 0x87, 0x90, 0xa4, 0x91, 0x3f, 0x1f, 0xa6, 0x76,
         0x01},
    .parent_id =
        {0xff, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
         0x01},
    .timestamp = 3,
    .duration = 0,
    .type = TimelineItemTypePin,
    .layout = LayoutIdTest,
  },
};

static TimelineItem item3 = {
  .header = {
    .id =
        {0x7c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d, 0xe2,
         0x05},
    .parent_id =
        {0xff, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
         0x02},
    .timestamp = 4,
    .duration = 0,
    .type = TimelineItemTypePin,
    .layout = LayoutIdTest,
  }
};

static TimelineItem item4 = {
  .header = {
    .id =
        {0x8c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d, 0xe2,
         0x05},
    .parent_id =
        {0xff, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
         0x03},
    .timestamp = 4,
    .duration = 0,
    .type = TimelineItemTypePin,
    .layout = LayoutIdTest,
  }
};

static TimelineItem reminder_app_item = {
  .header = {
    .id =
        {0x9c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d, 0xe2,
         0x05},
    .parent_id = UUID_REMINDERS_DATA_SOURCE,
    .timestamp = 4,
    .duration = 0,
    .type = TimelineItemTypePin,
    .layout = LayoutIdTest,
  }
};

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(pin_db) {
  pin_db_init();
}

PBL_TEST_TEARDOWN(pin_db) {
  pin_db_deinit();
  fake_settings_reset();
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(pin_db, is_dirty_insert_from_phone) {
  // Insert a bunch of pins "from the phone"
  // They should NOT be dirty (the phone is the source of truth)
  pin_db_insert((uint8_t *)&item1.header.id, sizeof(TimelineItemId), (uint8_t *)&item1,
                sizeof(TimelineItem));
  pin_db_insert((uint8_t *)&item2.header.id, sizeof(TimelineItemId), (uint8_t *)&item2,
                sizeof(TimelineItem));
  pin_db_insert((uint8_t *)&item3.header.id, sizeof(TimelineItemId), (uint8_t *)&item3,
                sizeof(TimelineItem));
  pin_db_insert((uint8_t *)&item4.header.id, sizeof(TimelineItemId), (uint8_t *)&item4,
                sizeof(TimelineItem));

  bool is_dirty = true;
  pbl_test_assert_eq(pin_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(!is_dirty);

  BlobDBDirtyItem *dirty_list = pin_db_get_dirty_list();
  pbl_test_assert(!dirty_list);
}

PBL_TEST(pin_db, is_dirty_insert_locally) {
  // Insert a bunch of pins "from the watch"
  // These should not be dirty because they are not from the reminders app
  pin_db_insert_item(&item1);
  pin_db_insert_item(&item2);
  pin_db_insert_item(&item3);
  pin_db_insert_item(&item4);

  bool is_dirty = true;
  pbl_test_assert_eq(pin_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(!is_dirty);

  BlobDBDirtyItem *dirty_list = pin_db_get_dirty_list();
  pbl_test_assert(!dirty_list);

  pin_db_insert_item(&reminder_app_item);
  pbl_test_assert_eq(pin_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(is_dirty);

  dirty_list = pin_db_get_dirty_list();
  pbl_test_assert(dirty_list);
  pbl_test_assert(list_count((ListNode *)dirty_list) == 1);

  // Mark the reminder item as synced
  pin_db_mark_synced((uint8_t *)&reminder_app_item.header.id, sizeof(TimelineItemId));

  // And nothing should be dirty
  pbl_test_assert_eq(pin_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(!is_dirty);

  dirty_list = pin_db_get_dirty_list();
  pbl_test_assert(!dirty_list);
}

PBL_TEST(pin_db, set_status_bits) {
  pin_db_insert_item(&item1);
  TimelineItem item;
  pbl_test_assert_ok(pin_db_read_item_header(&item, &item1.header.id));
  pbl_test_assert_eq(item.header.status, 0);

  pbl_test_assert_ok(pin_db_set_status_bits(&item1.header.id, TimelineItemStatusDismissed));
  pbl_test_assert_ok(pin_db_read_item_header(&item, &item1.header.id));
  pbl_test_assert_eq(item.header.status, TimelineItemStatusDismissed);
}

PBL_TEST(pin_db, flush_keeps_watch_pins) {
  TimelineItem watch_item = item2;
  watch_item.header.from_watch = true;

  pbl_test_assert_ok(pin_db_insert_item(&item1));
  pbl_test_assert_ok(pin_db_insert_item(&watch_item));
  pbl_test_assert_ok(pin_db_insert_item(&item3));

  pbl_test_assert_ok(pin_db_flush());

  pbl_test_assert_eq(pin_db_get_len((uint8_t *)&item1.header.id, sizeof(TimelineItemId)), 0);
  pbl_test_assert_eq(pin_db_get_len((uint8_t *)&item3.header.id, sizeof(TimelineItemId)), 0);

  TimelineItem item;
  pbl_test_assert_ok(pin_db_read_item_header(&item, &watch_item.header.id));
  pbl_test_assert(item.header.from_watch);
}

// 64-bit times
////////////////////////////////////////////////////////////////

static int prv_insert_at(time_t timestamp) {
  TimelineItem src = item1;
  src.header.timestamp = timestamp;
  SerializedTimelineItemHeader hdr;
  timeline_item_serialize_header(&src, &hdr);
  return pin_db_insert((uint8_t *)&item1.header.id, sizeof(TimelineItemId), (uint8_t *)&hdr,
                       sizeof(hdr));
}

PBL_TEST(pin_db, stores_64_bit_times) {
  // Past 2106
  pbl_test_assert_ok(prv_insert_at((time_t)5000000000LL));

  TimelineItem item;
  pbl_test_assert_ok(pin_db_read_item_header(&item, &item1.header.id));
  pbl_test_assert(item.header.timestamp == (time_t)5000000000LL);
  pbl_test_assert(uuid_equal(&item.header.parent_id, &item1.header.parent_id));
  pbl_test_assert_eq(item.header.layout, LayoutIdTest);
  pbl_test_assert_eq(pin_db_get_len((uint8_t *)&item1.header.id, sizeof(TimelineItemId)),
                     sizeof(SerializedTimelineItemHeader));
}
