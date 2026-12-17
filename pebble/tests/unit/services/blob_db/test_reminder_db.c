/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/pp/session.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/endpoint_private.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/timeline/reminders.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_session.h>
#include <fake_settings.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////////////////////////////////

void reminders_handle_reminder_removed(const Uuid *reminder_id) {
}

void blob_db2_set_accepting_messages(bool enabled) {
}

static int s_reminders_updated;

void reminders_handle_reminder_updated(const Uuid *reminder_id) {
  s_reminders_updated++;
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
    .type = TimelineItemTypeReminder,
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
    .type = TimelineItemTypeReminder,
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
    .type = TimelineItemTypeReminder,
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
    .type = TimelineItemTypeReminder,
    .layout = LayoutIdTest,
  }
};

static SerializedTimelineItemHeader bad_item = {
  .common =
      {
        .id =
            {0x8c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x42, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d,
             0xe2, 0x05},
        .timestamp = 3,
        .duration = 0,
        .type = TimelineItemTypeReminder,
        .layout = LayoutIdTest,
      },
  .num_attributes = 3,
};

static TimelineItem title_item1 = {
  .header =
      {
        .id =
            {0x9c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d,
             0xe2, 0x05},
        .timestamp = 1,
        .duration = 0,
        .type = TimelineItemTypeReminder,
        .layout = LayoutIdTest,
      },
  .attr_list = (AttributeList){
    .num_attributes = 1, .attributes = (Attribute[1]){{.id = AttributeIdTitle, .cstring = "test 1"}}
  }
};

static TimelineItem title_item2 = {
  .header =
      {
        .id =
            {0xac, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d,
             0xe2, 0x05},
        .timestamp = 1,
        .duration = 0,
        .type = TimelineItemTypeReminder,
        .layout = LayoutIdTest,
      },
  .attr_list = (AttributeList){
    .num_attributes = 1, .attributes = (Attribute[1]){{.id = AttributeIdTitle, .cstring = "test 2"}}
  }
};

static void prv_insert_default_reminders(void) {
  // add all four explicitly out of order
  pbl_test_assert_eq(0, reminder_db_insert_item(&item4));

  pbl_test_assert_eq(0, reminder_db_insert_item(&item2));

  pbl_test_assert_eq(0, reminder_db_insert_item(&item1));

  pbl_test_assert_eq(0, reminder_db_insert_item(&item3));
}

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(reminder_db) {
  reminder_db_init();
}

PBL_TEST_TEARDOWN(reminder_db) {
  reminder_db_deinit();
  fake_settings_reset();
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(reminder_db, basic_test) {
  prv_insert_default_reminders();

  // confirm all three are there
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item1.header.id, sizeof(Uuid)) > 0);
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item2.header.id, sizeof(Uuid)) > 0);
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item3.header.id, sizeof(Uuid)) > 0);

  // remove #1 and confirm it's deleted
  pbl_test_assert(0 == reminder_db_delete((uint8_t *)&item1.header.id, sizeof(Uuid)));
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item1.header.id, sizeof(Uuid)) == 0);

  // add 1 back so it's clean
  pbl_test_assert(0 == reminder_db_insert_item(&item1));
  TimelineItem temp = {};
  pbl_test_assert(0 == reminder_db_read((uint8_t *)&item1.header.id, sizeof(Uuid), (uint8_t *)&temp,
                                        sizeof(CommonTimelineItemHeader)));

  // Note: we set things to null because it makes it easier to compare two
  // TimelineItems with memcmp
  // check item 1
  memset(&temp, 0, sizeof(TimelineItem));
  pbl_test_assert(0 == reminder_db_next_item_header(&temp));
  pbl_test_assert(uuid_equal(&item1.header.id, &temp.header.id));
  temp.attr_list.attributes = nullptr;
  pbl_test_assert(memcmp(&item1, &temp, sizeof(TimelineItem)) == 0);
  pbl_test_assert(0 == reminder_db_delete_item(&temp.header.id, true /* send_event */));
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item1.header.id, sizeof(Uuid)) == 0);

  // check item 2
  memset(&temp, 0, sizeof(TimelineItem));
  pbl_test_assert(0 == reminder_db_next_item_header(&temp));
  pbl_test_assert(uuid_equal(&item2.header.id, &temp.header.id));
  temp.attr_list.attributes = nullptr;
  pbl_test_assert(memcmp(&item2, &temp, sizeof(TimelineItem)) == 0);
  pbl_test_assert(0 == reminder_db_delete_item(&temp.header.id, true /* send_event */));
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item2.header.id, sizeof(Uuid)) == 0);

  // check item 3 or 4
  memset(&temp, 0, sizeof(TimelineItem));
  pbl_test_assert(0 == reminder_db_next_item_header(&temp));
  if (uuid_equal(&item3.header.id, &temp.header.id)) {
    temp.attr_list.attributes = nullptr;
    timeline_item_free_allocated_buffer(&temp);
    pbl_test_assert(memcmp(&item3, &temp, sizeof(TimelineItem)) == 0);
    pbl_test_assert(0 == reminder_db_delete_item(&temp.header.id, true /* send_event */));
    pbl_test_assert(reminder_db_get_len((uint8_t *)&item3, sizeof(Uuid)) == 0);

    memset(&temp, 0, sizeof(TimelineItem));
    pbl_test_assert(0 == reminder_db_next_item_header(&temp));
    temp.attr_list.attributes = nullptr;
    pbl_test_assert(memcmp(&item4, &temp, sizeof(TimelineItem)) == 0);
    pbl_test_assert(0 == reminder_db_delete_item(&temp.header.id, true /* send_event */));
    pbl_test_assert(reminder_db_get_len((uint8_t *)&item4.header.id, sizeof(Uuid)) == 0);
  } else {
    temp.attr_list.attributes = nullptr;
    pbl_test_assert(memcmp(&item4, &temp, sizeof(TimelineItem)) == 0);
    pbl_test_assert(0 == reminder_db_delete_item(&temp.header.id, true /* send_event */));
    pbl_test_assert(reminder_db_get_len((uint8_t *)&item4, sizeof(Uuid)) == 0);

    memset(&temp, 0, sizeof(TimelineItem));
    pbl_test_assert(0 == reminder_db_next_item_header(&temp));
    temp.attr_list.attributes = nullptr;
    pbl_test_assert(memcmp(&item3, &temp, sizeof(TimelineItem)) == 0);
    pbl_test_assert(0 == reminder_db_delete_item(&temp.header.id, true /* send_event */));
    pbl_test_assert(reminder_db_get_len((uint8_t *)&item3.header.id, sizeof(Uuid)) == 0);
  }

  pbl_test_assert(-ENOENT == reminder_db_next_item_header(&temp));
}

PBL_TEST(reminder_db, size_test) {
  prv_insert_default_reminders();

  pbl_test_assert(sizeof(SerializedTimelineItemHeader) ==
                  reminder_db_get_len((uint8_t *)&item1.header.id, sizeof(TimelineItemId)));

  pbl_test_assert(sizeof(SerializedTimelineItemHeader) ==
                  reminder_db_get_len((uint8_t *)&item2.header.id, sizeof(TimelineItemId)));

  pbl_test_assert(sizeof(SerializedTimelineItemHeader) ==
                  reminder_db_get_len((uint8_t *)&item3.header.id, sizeof(TimelineItemId)));
}

PBL_TEST(reminder_db, wrong_type_test) {
  TimelineItem not_a_reminder = {
    .header = {
      .id =
          {0x99, 0xcb, 0x7c, 0x75, 0x8a, 0x35, 0x44, 0x87, 0x90, 0xa4, 0x91, 0x3f, 0x1f, 0xa6, 0x76,
           0x01},
      .timestamp = 0,
      .duration = 0,
      .type = TimelineItemTypeNotification
    }
  };

  pbl_test_assert(-EINVAL == reminder_db_insert_item(&not_a_reminder));
}

PBL_TEST(reminder_db, delete_parent) {
  prv_insert_default_reminders();

  const TimelineItemId *parent_id = &item1.header.parent_id;
  // confirm the two are here
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item1.header.id, sizeof(Uuid)) > 0);
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item2.header.id, sizeof(Uuid)) > 0);
  // remove the two that share a parent
  pbl_test_assert_eq(reminder_db_delete_with_parent(parent_id), 0);
  // confirm the two are gone
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item1.header.id, sizeof(Uuid)) == 0);
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item2.header.id, sizeof(Uuid)) == 0);
  // confirm the others are still here
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item3.header.id, sizeof(Uuid)) > 0);
  pbl_test_assert(reminder_db_get_len((uint8_t *)&item4.header.id, sizeof(Uuid)) > 0);
}

PBL_TEST(reminder_db, bad_item) {
  pbl_test_assert(0 != reminder_db_insert((uint8_t *)&bad_item.common.id, UUID_SIZE,
                                          (uint8_t *)&bad_item, sizeof(bad_item)));
}

PBL_TEST(reminder_db, read_nonexistant) {
  TimelineItem item = {};
  pbl_test_assert_eq(-ENOENT, reminder_db_read_item(&item, &bad_item.common.id));
}

PBL_TEST(reminder_db, find_by_timestamp_title) {
  prv_insert_default_reminders();

  // Add items with title attributes for searching (out of order for worst-case scenario)
  pbl_test_assert(0 == reminder_db_insert_item(&title_item2));
  pbl_test_assert(0 == reminder_db_insert_item(&title_item1));

  TimelineItem reminder;

  // Test non-matching title and timestamp
  pbl_test_assert(!reminder_db_find_by_timestamp_title(0, "nonexistent title", nullptr, &reminder));

  // Test matching timestamp, but not title
  pbl_test_assert(!reminder_db_find_by_timestamp_title(title_item1.header.timestamp,
                                                       "nonexistent title", nullptr, &reminder));

  // Test matching title, but not timestamp
  pbl_test_assert(!reminder_db_find_by_timestamp_title(
      0, title_item1.attr_list.attributes[0].cstring, nullptr, &reminder));

  // Confirm proper item is returned for search criteria
  pbl_test_assert(reminder_db_find_by_timestamp_title(title_item1.header.timestamp,
                                                      title_item1.attr_list.attributes[0].cstring,
                                                      nullptr, &reminder));
  pbl_test_assert(uuid_equal(&reminder.header.id, &title_item1.header.id));
}

PBL_TEST(reminder_db, is_dirty_insert_from_phone) {
  // Insert a bunch of reminders "from the phone"
  // They should NOT be dirty (the phone is the source of truth)
  reminder_db_insert((uint8_t *)&item1.header.id, sizeof(TimelineItemId), (uint8_t *)&item1,
                     sizeof(TimelineItem));
  reminder_db_insert((uint8_t *)&item2.header.id, sizeof(TimelineItemId), (uint8_t *)&item2,
                     sizeof(TimelineItem));
  reminder_db_insert((uint8_t *)&item3.header.id, sizeof(TimelineItemId), (uint8_t *)&item3,
                     sizeof(TimelineItem));
  reminder_db_insert((uint8_t *)&item4.header.id, sizeof(TimelineItemId), (uint8_t *)&item4,
                     sizeof(TimelineItem));

  bool is_dirty = true;
  pbl_test_assert_eq(reminder_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(!is_dirty);

  BlobDBDirtyItem *dirty_list = reminder_db_get_dirty_list();
  pbl_test_assert(!dirty_list);
}

PBL_TEST(reminder_db, is_dirty_insert_locally) {
  // Insert a bunch of reminders "from the watch"
  // These should be dirty (the phone is the source of truth)
  const int num_reminders = 4;
  reminder_db_insert_item(&item1);
  reminder_db_insert_item(&item2);
  reminder_db_insert_item(&item3);
  reminder_db_insert_item(&item4);

  bool is_dirty = false;
  pbl_test_assert_eq(reminder_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(is_dirty);

  BlobDBDirtyItem *dirty_list = reminder_db_get_dirty_list();
  pbl_test_assert(dirty_list);
  pbl_test_assert(list_count((ListNode *)dirty_list) == num_reminders);

  // Mark some items as synced
  reminder_db_mark_synced((uint8_t *)&item1.header.id, sizeof(TimelineItemId));
  reminder_db_mark_synced((uint8_t *)&item3.header.id, sizeof(TimelineItemId));

  // We should now only have 2 dirty items
  pbl_test_assert_eq(reminder_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(is_dirty);

  dirty_list = reminder_db_get_dirty_list();
  pbl_test_assert(dirty_list);
  pbl_test_assert_eq(list_count((ListNode *)dirty_list), 2);

  // Mark the final 2 items as synced
  reminder_db_mark_synced((uint8_t *)&item2.header.id, sizeof(TimelineItemId));
  reminder_db_mark_synced((uint8_t *)&item4.header.id, sizeof(TimelineItemId));

  // And nothing should be dirty
  pbl_test_assert_eq(reminder_db_is_dirty(&is_dirty), 0);
  pbl_test_assert(!is_dirty);

  dirty_list = reminder_db_get_dirty_list();
  pbl_test_assert(!dirty_list);
}

PBL_TEST(reminder_db, set_status_bits) {
  reminder_db_insert_item(&item1);
  SerializedTimelineItemHeader item;
  pbl_test_assert_ok(reminder_db_read((uint8_t *)&item1.header.id, sizeof(Uuid), (uint8_t *)&item,
                                      sizeof(SerializedTimelineItemHeader)));
  pbl_test_assert_eq(item.common.status & 0xFF, 0);

  pbl_test_assert_ok(reminder_db_set_status_bits(&item1.header.id, TimelineItemStatusReminded));
  pbl_test_assert_ok(reminder_db_read((uint8_t *)&item1.header.id, sizeof(Uuid), (uint8_t *)&item,
                                      sizeof(SerializedTimelineItemHeader)));
  pbl_test_assert_eq(item.common.status & 0xFF, TimelineItemStatusReminded);
}

extern void blob_db_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t length);
extern void blob_db_set_accepting_messages(bool enabled);

static uint8_t s_response[3];

static void prv_sent_cb(uint16_t endpoint_id, const uint8_t *data, unsigned int data_length) {
  pbl_test_assert_eq(data_length, sizeof(s_response));
  memcpy(s_response, data, sizeof(s_response));
}

PBL_TEST(reminder_db, insert_32_bit_from_phone) {
  // A shown reminder past 2038, sent with INSERT by a phone that also has 64-bit times
  TimelineItem src = item1;
  src.header.timestamp = 3000000000LL;
  src.header.reminded = true;
  SerializedTimelineItemHeader hdr;
  timeline_item_serialize_header(&src, &hdr);
  uint8_t val32[sizeof(hdr)];
  memcpy(val32, &hdr, sizeof(hdr));
  const size_t len32 = timeline_item_serialized_narrow(val32, sizeof(hdr));

  uint8_t msg[5 + sizeof(Uuid) + 2 + sizeof(hdr)] = {
    BLOB_DB_COMMAND_INSERT, 0x34, 0x12, BlobDBIdReminders, sizeof(Uuid)
  };
  size_t len = 5;
  memcpy(&msg[len], &src.header.id, sizeof(Uuid));
  len += sizeof(Uuid);
  msg[len++] = len32 & 0xff;
  msg[len++] = len32 >> 8;
  memcpy(&msg[len], val32, len32);
  len += len32;

  fake_comm_session_init();
  struct fake_transport *transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, prv_sent_cb);
  struct pbl_pp_session *session = fake_transport_set_connected(transport, true /* connected */);
  pbl_test_assert(pbl_pp_session_has_capability(session, PBL_PP_CAP_TIME64));
  blob_db_set_accepting_messages(true);
  s_reminders_updated = 0;
  blob_db_protocol_msg_callback(session, msg, len);
  fake_comm_session_process_send_next();
  fake_comm_session_cleanup();
  pbl_test_assert_eq(s_response[2], BLOB_DB_SUCCESS);

  // Seen as already shown, with its full time
  pbl_test_assert_eq(s_reminders_updated, 1);
  TimelineItem item;
  pbl_test_assert_ok(reminder_db_read_item(&item, &src.header.id));
  pbl_test_assert(item.header.timestamp == 3000000000LL);
  pbl_test_assert(item.header.reminded);
  timeline_item_free_allocated_buffer(&item);
}
