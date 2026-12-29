/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/util/list.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/phone_call_util.h>
#include <pebble/services/timeline/timeline.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <pbl/util/units.h>

#include <fake_pbl_malloc.h>
#include <fake_rtc.h>
#include <fake_settings.h>
#include <pebble/services/time.h>

static TimezoneInfo tz = {
  .tm_gmtoff = -8 * 60 * 60, // PST
};

// Stubs
////////////////////////////////////////////////////////////////

struct TimelineNode {
  ListNode node;
  int index;
  Uuid id;
  time_t timestamp;
  uint16_t duration;
  bool all_day;
};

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

void notifications_handle_notification_acted_upon(Uuid *notification_id) {
  return;
}

void notifications_handle_notification_removed(Uuid *notification_id) {
  return;
}

// Data
/////////////////////////
static TimelineItem
    s_items[] =
        {
          {
            .header =
                {
                  // [0]
                  .id =
                      {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65,
                       0x72, 0x22, 0xb1},
                  .parent_id = {},
                  .timestamp = 1421178061, // Tue Jan 13 11:41:01 2015 PST
                  .duration = 1,
                  .type = TimelineItemTypePin,
                  .flags = 0,
                  .layout = LayoutIdTest,
                },
            .attr_list =
                {
                  .num_attributes = 0,
                  .attributes = nullptr,
                },
            .action_group =
                {
                  .num_actions = 0,
                  .actions = nullptr,
                },
            .allocated_buffer = nullptr,
          },
          {
            .header =
                {
                  // [1]
                  .id =
                      {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65,
                       0x72, 0x22, 0xb2},
                  .parent_id = {},
                  .timestamp = 1421183642, // Tue Jan 13 13:14:02 2015 PST
                  .duration = 10,
                  .type = TimelineItemTypePin,
                  .flags = 0,
                  .layout = LayoutIdTest,
                },
            .attr_list =
                {
                  .num_attributes = 0,
                  .attributes = nullptr,
                },
            .action_group =
                {
                  .num_actions = 0,
                  .actions = nullptr,
                },
            .allocated_buffer = nullptr,
          },
          {
            .header =
                {
                  // [2]
                  .id =
                      {
                        0x6b,
                        0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22, 0xb3
                      },
                  .parent_id = {},
                  .timestamp = 1421183642, // Tue Jan 13 13:14:02 2015 PST
                  .duration = 2,
                  .type = TimelineItemTypePin,
                  .flags = 0,
                  .layout = LayoutIdTest,
                },
            .attr_list =
                {
                  .num_attributes = 0,
                  .attributes = nullptr,
                },
            .action_group =
                {
                  .num_actions = 0,
                  .actions = nullptr,
                },
            .allocated_buffer = nullptr,
          },
          {
            .header =
                {
                  // [3]
                  .id =
                      {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65,
                       0x72, 0x22, 0xb4},
                  .parent_id = {},
                  .timestamp = 1421183642, // Tue Jan 13 13:14:02 2015 PST
                  .duration = 30,
                  .type = TimelineItemTypePin,
                  .flags = 0,
                  .layout = LayoutIdTest,
                },
            .attr_list =
                {
                  .num_attributes = 0,
                  .attributes = nullptr,
                },
            .action_group =
                {
                  .num_actions = 0,
                  .actions = nullptr,
                },
            .allocated_buffer = nullptr,
          },
          {
            .header =
                {
                  // [4]
                  .id =
                      {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65,
                       0x72, 0x22, 0xb5},
                  .parent_id = {},
                  .timestamp = 1421178061, // Tue Jan 13 11:41:01 2015 PST
                  .duration = 5,
                  .type = TimelineItemTypePin,
                  .flags = 0,
                  .layout = LayoutIdTest,
                },
            .attr_list =
                {
                  .num_attributes = 0,
                  .attributes = nullptr,
                },
            .action_group =
                {
                  .num_actions = 0,
                  .actions = nullptr,
                },
            .allocated_buffer = nullptr,
          },
          {
            .header =
                {
                  // [5]
                  .id =
                      {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65,
                       0x72, 0x22, 0xb6},
                  .parent_id = {},
                  .timestamp = 1421183462, // Tue Jan 13 13:11:02 PST 2015
                  .duration = 4,
                  .type = TimelineItemTypePin,
                  .flags = 0,
                  .layout = LayoutIdTest,
                },
            .attr_list =
                {
                  .num_attributes = 0,
                  .attributes = nullptr,
                },
            .action_group =
                {
                  .num_actions = 0,
                  .actions = nullptr,
                },
            .allocated_buffer = nullptr,
          }
};

// items with long duration
static TimelineItem s_long_items[] = {
  {.header =
       {
         .id = {0xaa},
         .timestamp = 10000,
         .duration = 30,
         .type = TimelineItemTypePin,
         .flags = 0,
         .layout = LayoutIdTest,
       }},
  {.header =
       {
         .id = {0xbb},
         .timestamp = 12000,
         .duration = 30,
         .type = TimelineItemTypePin,
         .flags = 0,
         .layout = LayoutIdTest,
       }},
  {.header =
       {
         .id = {0xcc},
         .timestamp = 14000,
         .duration = 30,
         .type = TimelineItemTypePin,
         .flags = 0,
         .layout = LayoutIdTest,
       }},
  {.header =
       {
         .id = {0xdd},
         .timestamp = 16000,
         .duration = 30,
         .type = TimelineItemTypePin,
         .flags = 0,
         .layout = LayoutIdTest,
       }},
  {.header = {
     .id = {0xee},
     .timestamp = 18000,
     .duration = 30,
     .type = TimelineItemTypePin,
     .flags = 0,
     .layout = LayoutIdTest,
   }}
};

// all day item
static TimelineItem s_all_day_items[] = {
  {
    .header =
        {
          .id = {0x01},
          .parent_id = {},
          .timestamp = 1421020800, // midnight jan 12, 2015 UTC
          .duration = PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .all_day = 1,
          .layout = LayoutIdTest,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  },
  {
    .header =
        {
          .id = {0x02},
          .parent_id = {},
          .timestamp = 1421107200, // Tue Jan 13 midnight 2015 UTC
          .duration = PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .all_day = 1,
          .layout = LayoutIdTest,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  },
  {
    .header =
        {
          .id = {0x03},
          .parent_id = {},
          .timestamp = 1421107200, // Tue Jan 13 midnight 2015 UTC
          .duration = PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .all_day = 1,
          .layout = LayoutIdTest,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  }
};

static const int s_feb_5_midnight = 1423123200;     // 2015 PST
static const int s_feb_5_midnight_utc = 1423094400; // 2015 UTC

// extra case -- one all day event, one event from 8:00 to 10:00, and one from 8:15-8:16
// should cover most edge cases since it deals with all day events and skipping events
// that have past by endtime
static TimelineItem s_extra_case_items[] = {
  {
    .header =
        {
          .id = {0xbb},
          .parent_id = {},
          .timestamp = s_feb_5_midnight_utc,
          .duration = PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .all_day = 1,
          .layout = LayoutIdTest,
        },
  },
  {.header =
       {
         .id = {0xcc},
         .parent_id = {},
         .timestamp = s_feb_5_midnight + 8 * 60 * 60, // 8:00-10:00 am
         .duration = 120,
         .type = TimelineItemTypePin,
         .flags = 0,
         .layout = LayoutIdTest,
       }},
  {.header = {
     .id = {0xdd},
     .parent_id = {},
     .timestamp = s_feb_5_midnight + 8 * 60 * 60 + 15 * 60, // 8:15-8:16 am
     .duration = 1,
     .type = TimelineItemTypePin,
     .flags = 0,
     .layout = LayoutIdTest,
   }}
};

// Setup
/////////////////////////

PBL_TEST_SETUP(timeline) {
  fake_rtc_init(0, 0);
  // Note: creating a settings file is going to result in one malloc for the FD name
  pin_db_init();
  time_util_update_timezone(&tz, 0, 0);
  uint8_t num_net_allocs = fake_pbl_malloc_num_net_allocs();
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(s_items); ++i) {
    pbl_test_assert_eq(pin_db_insert_item(&s_items[i]), 0);
  }
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), num_net_allocs);
}

PBL_TEST_TEARDOWN(timeline) {
  fake_settings_reset();
  fake_pbl_malloc_clear_tracking();
}

// Tests
///////////////////////////
PBL_TEST(timeline, all_forwards) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  // check first
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  // check second
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check third
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[5].header.id));
  // check second again
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check fourth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[2].header.id));
  // check fifth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  // check sixth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));

  // check rollover behaviour
  pbl_test_assert(!iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));
  pbl_test_assert(state.node);

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
}

PBL_TEST(timeline, forward_and_back) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  // check first
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  // check second
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check first again
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));

  pbl_test_assert(!iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  pbl_test_assert(state.node);
}

PBL_TEST(timeline, none_forwards) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421188000),
      -ENOENT);
}

PBL_TEST(timeline, all_backwards) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // Note: 1421188000 == Tue Jan 13 14:26:40 PST 2015
  // check first
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421188000), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));
  // check second
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  // check third
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[2].header.id));
  // check fourth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[5].header.id));
  // check third again
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[2].header.id));
  // check fifth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check sixth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
}

PBL_TEST(timeline, none_backwards) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421178000), -ENOENT);
}

PBL_TEST(timeline, middle_forwards) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // check first
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421183640), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[5].header.id));
  pbl_test_assert(iter_next(&iterator));
  // check second
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[2].header.id));
  // check third
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  // check fourth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));
  // check third again
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  // check done
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(iter_next(&iterator) == false);
}

PBL_TEST(timeline, middle_backwards) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // check first
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421183640), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check second
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  // check done
  pbl_test_assert(iter_next(&iterator) == false);
}

static void prv_insert_long_items(void) {
  pbl_test_assert_eq(pin_db_flush(), 0);
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(s_long_items); i++) {
    pbl_test_assert_eq(pin_db_insert_item(&s_long_items[i]), 0);
  }
}

PBL_TEST(timeline, long_middle_past) {
  prv_insert_long_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // initialize it to be 11 min after item cc has started
  timeline_init(&head);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 14700),
                     0);

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[1].header.id));

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[0].header.id));

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[1].header.id));

  pbl_test_assert(!iter_prev(&iterator));
}

PBL_TEST(timeline, long_middle_future) {
  prv_insert_long_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  // initialize it to be 11 min after item cc has started
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 14700), 0);

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[2].header.id));

  pbl_test_assert(iter_next(&iterator));

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[3].header.id));

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[4].header.id));
  pbl_test_assert(!iter_next(&iterator));

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[3].header.id));

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_long_items[2].header.id));

  pbl_test_assert(!iter_prev(&iterator));
}

static int prv_num_items(Iterator iterator) {
  int n = 1;
  while (iter_next(&iterator)) {
    n++;
  }
  return n;
}

PBL_TEST(timeline, gc_past) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  // Tue Jan 13 11:40:00 PST 2015
  pbl_realtime_set(1421178000);
  fake_pbl_malloc_clear_tracking();
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);
  pbl_test_assert_eq(prv_num_items(iterator), 6);

  // Thursday Jan 16 00:00:00 PST 2015
  // No items within window
  pbl_realtime_set(1421395200);
  head = nullptr;
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421395200), -ENOENT);

  fake_pbl_malloc_clear_tracking();
  // Thursday Jan 16 14:00:00 PST 2015
  // all items garbage collected
  pbl_realtime_set(1421445600);
  head = nullptr;
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421445600), -ENOENT);

  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
}

static void prv_insert_all_day_items(void) {
  for (int i = 0; i < PBL_ARRAY_SIZE(s_all_day_items); i++) {
    pbl_test_assert_eq(pin_db_insert_item(&s_all_day_items[i]), 0);
  }
}

PBL_TEST(timeline, all_day_future) {
  prv_insert_all_day_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  // start 11:40 AM, earlier than all timed events for that day
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);
  Uuid first_all_day_event = state.pin.header.id;
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[1].header.id) ||
                  uuid_equal(&state.pin.header.id, &s_all_day_items[2].header.id));
  pbl_test_assert(state.node->all_day);
  // check that the item we see is timestamped at local midnight rather than utc midnight
  // 1421136000 is midnight Jan 13, PST
  pbl_test_assert_eq(state.pin.header.timestamp, 1421136000);

  // second all day event
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[1].header.id) ||
                  uuid_equal(&state.pin.header.id, &s_all_day_items[2].header.id));
  pbl_test_assert(!uuid_equal(&first_all_day_event, &state.pin.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.pin.header.timestamp, 1421136000);

  // back to the first
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&first_all_day_event, &state.pin.header.id));
  pbl_test_assert(state.node->all_day);

  // correct end of line behaviour
  pbl_test_assert(!iter_prev(&iterator));
}

PBL_TEST(timeline, all_day_future_with_others) {
  prv_insert_all_day_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  // start 11:40 AM, earlier than all timed events for that day
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);
  Uuid first_all_day_event = state.pin.header.id;
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[1].header.id) ||
                  uuid_equal(&state.pin.header.id, &s_all_day_items[2].header.id));
  pbl_test_assert(state.node->all_day);
  // check that the item we see is timestamped at local midnight rather than utc midnight
  // 1421136000 is midnight Jan 13, PST
  pbl_test_assert_eq(state.pin.header.timestamp, 1421136000);

  // second all day event
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[1].header.id) ||
                  uuid_equal(&state.pin.header.id, &s_all_day_items[2].header.id));
  pbl_test_assert(!uuid_equal(&first_all_day_event, &state.pin.header.id));
  pbl_test_assert(state.node->all_day);

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  // check second
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check third
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[5].header.id));
  // check second again
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check fourth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[2].header.id));
  // check fifth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  // check sixth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));

  // check rollover behaviour
  pbl_test_assert(!iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
}

PBL_TEST(timeline, all_day_past) {
  prv_insert_all_day_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;
  TimelineItem earlier_item = {
    .header = {
      .id = {0x04},
      .parent_id = {},
      .timestamp = 1421049600 + 9 * 60 * 60, // 9am on Jan 12, 2015
      .duration = 20,
      .type = TimelineItemTypePin,
      .flags = 0,
      .layout = LayoutIdTest,
    }
  };

  pbl_test_assert_eq(pin_db_insert_item(&earlier_item), 0);

  // start 11:40 AM, earlier than all timed events for that day
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421178000), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &earlier_item.header.id));
  pbl_test_assert(!state.node->all_day);

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[0].header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert(!iter_next(&iterator));

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(!iter_prev(&iterator));
}

PBL_TEST(timeline, all_day_middle_past) {
  prv_insert_all_day_items();

  // 1421183640 is 13:14 on Jan 13, 2015
  // after first timed event of the day but not all of them
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast, 1421183640), 0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  // check all day events
  pbl_test_assert(iter_next(&iterator));
  Uuid first_all_day_event = state.pin.header.id;
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[1].header.id) ||
                  uuid_equal(&state.pin.header.id, &s_all_day_items[2].header.id));
  pbl_test_assert(state.node->all_day);

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[1].header.id) ||
                  uuid_equal(&state.pin.header.id, &s_all_day_items[2].header.id));
  pbl_test_assert(!uuid_equal(&first_all_day_event, &state.pin.header.id));
  pbl_test_assert(state.node->all_day);

  // yesterday's all day event
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_all_day_items[0].header.id));

  pbl_test_assert(!iter_next(&iterator));
}

static void prv_insert_extra_case_items(void) {
  pin_db_flush();
  for (int i = 0; i < PBL_ARRAY_SIZE(s_extra_case_items); i++) {
    pbl_test_assert_eq(pin_db_insert_item(&s_extra_case_items[i]), 0);
  }
}

// 5am, no events passed
PBL_TEST(timeline, extra_case_forwards) {
  prv_insert_extra_case_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        s_feb_5_midnight + 5 * 60 * 60),
                     0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[0].header.id));

  // check next
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[1].header.id));

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[2].header.id));

  pbl_test_assert(!iter_next(&iterator));
}

// 5am, no events passed
PBL_TEST(timeline, extra_case_none_backwards) {
  prv_insert_extra_case_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast,
                                        s_feb_5_midnight + 5 * 60 * 60),
                     -ENOENT);
}

// 8:16 am. 8:15 event is in future but not 8:00 event
PBL_TEST(timeline, extra_case_middle_future) {
  prv_insert_extra_case_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                         s_feb_5_midnight + 8 * PBL_SEC_PER_HOUR + 16 * PBL_SEC_PER_MIN),
      0);

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[1].header.id));

  pbl_test_assert(iter_next(&iterator));

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[2].header.id));

  pbl_test_assert(!iter_next(&iterator));
}

// 8:16 am, 8:00 event has passed but not 8:15 event
PBL_TEST(timeline, extra_case_middle_past) {
  prv_insert_extra_case_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast,
                                        s_feb_5_midnight + 8 * 60 * 60 + 16 * 60),
                     0);

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[0].header.id));

  pbl_test_assert(!iter_next(&iterator));
}

// 11 am, all events passed
PBL_TEST(timeline, extra_case_backwards) {
  prv_insert_extra_case_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionPast,
                                        s_feb_5_midnight + 11 * 60 * 60),
                     0);
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[2].header.id));

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[1].header.id));

  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_extra_case_items[0].header.id));

  pbl_test_assert(!iter_next(&iterator));
}

// 11 am
PBL_TEST(timeline, extra_case_none_forwards) {
  prv_insert_extra_case_items();

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        s_feb_5_midnight + 11 * 60 * 60),
                     -ENOENT);
}

PBL_TEST(timeline, two_iterators) {
  uint8_t init_net_allocs = fake_pbl_malloc_num_net_allocs();
  Iterator iterator1 = {};
  Iterator iterator2 = {};
  TimelineIterState state1 = {};
  TimelineIterState state2 = {};
  TimelineNode *head = nullptr;

  // first iterator should alloc all the memory for all items
  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator1, &state1, &head, TimelineIterDirectionFuture, 1421178000), 0);
  // should have one alloc for each node in list, + 1 for the current timelineitem
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(),
                     init_net_allocs + PBL_ARRAY_SIZE(s_items) + 1);

  // second iterator should not alloc any more memory
  pbl_test_assert_eq(
      timeline_iter_init(&iterator2, &state2, &head, TimelineIterDirectionFuture, 1421178000), 0);
  // should have one alloc for each node in list, + 1 for the current timelineitem
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(),
                     init_net_allocs + PBL_ARRAY_SIZE(s_items) + 2);

  // deinit should free all the memory
  timeline_iter_deinit(&iterator1, &state1, &head);
  timeline_iter_deinit(&iterator2, &state2, &head);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), init_net_allocs);
}

PBL_TEST(timeline, delete_on_iterator) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);
  // s_items[0] is the earliest pin, followed by s_items[4]
  pbl_test_assert_eq(pin_db_delete((uint8_t *)&s_items[0].header.id, sizeof(Uuid)), 0);

  // next item should be items 4, going back should skip over items[0]
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));

  pbl_test_assert(!iter_prev(&iterator));
  timeline_iter_deinit(&iterator, &state, &head);
}

PBL_TEST(timeline, skip_deleted_item) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);

  pbl_test_assert_eq(pin_db_delete((uint8_t *)&s_items[4].header.id, sizeof(Uuid)), 0);

  // next item should be items[5], going back should skip over items[4]
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[5].header.id));

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(!iter_prev(&iterator));
  pbl_test_assert(state.node);
  timeline_iter_deinit(&iterator, &state, &head);
}

PBL_TEST(timeline, delete_last_items) {
  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  timeline_init(&head);
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1421178000), 0);

  // delete item 2, iterate to the end, check that everything still works
  pbl_test_assert_eq(pin_db_delete((uint8_t *)&s_items[2].header.id, sizeof(Uuid)), 0);

  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[0].header.id));
  // check second
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check third
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[5].header.id));
  // check second again
  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[4].header.id));
  // check fourth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  // check fifth
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));
  // check sixth
  pbl_test_assert(!iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[3].header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &s_items[3].header.id));
  pbl_test_assert(state.node);

  pbl_test_assert(iter_prev(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &s_items[1].header.id));
  timeline_iter_deinit(&iterator, &state, &head);
}

PBL_TEST(timeline, multiday) {
  TimelineItem multiday_item = {
    .header =
        {
          .id =
              {0x29, 0xac, 0xd8, 0xb5, 0x9, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x3, 0x64, 0xd0, 0x5b,
               0x9b, 0xc2},
          .parent_id = {},
          .timestamp = 1425312000, // 8:00 AM March 2 2015 PST
          .duration =
              (16 + (2 * 24) + 13) * PBL_MIN_PER_HOUR, // lasts until March 5 1pm (4 days total)
          .type = TimelineItemTypePin,
          .layout = LayoutIdTest,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  };

  pbl_test_assert(timeline_add(&multiday_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  // 1425272400 is 21:00 March 1 2015 PST
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1425272400), 0);
  time_t midnight_march_2_pst = 1425283200;

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &multiday_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &multiday_item.header.id));
  pbl_test_assert(!state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, 1425312000);
  pbl_test_assert_eq(state.node->duration, 16 * 60);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst);

  // day 2
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &multiday_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &multiday_item.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, 1425369600);
  pbl_test_assert_eq(state.node->duration, PBL_MIN_PER_DAY);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst + PBL_SEC_PER_DAY);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 4 deletes
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
}

PBL_TEST(timeline, all_day_single_day) {
  const time_t midnight_march_3_utc = 1425340800;
  TimelineItem all_day_item = {
    .header = {
      .id =
          {0x29, 0xac, 0xd8, 0xb5, 0x09, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x03, 0x64, 0xd0, 0x5b, 0x9b,
           0xc2},
      .timestamp = midnight_march_3_utc,
      .duration = PBL_MIN_PER_DAY,
      .type = TimelineItemTypePin,
      .layout = LayoutIdTest,
      .all_day = 1,
    },
  };

  pbl_test_assert(timeline_add(&all_day_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  const time_t time_21_00_march_1_pst = 1425272400;
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        time_21_00_march_1_pst),
                     0);
  const time_t midnight_march_3_pst = 1425369600;

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &all_day_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &all_day_item.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_3_pst);
  pbl_test_assert_eq(state.node->duration, PBL_MIN_PER_DAY);
  pbl_test_assert_eq(state.current_day, midnight_march_3_pst);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 1 delete
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
}

PBL_TEST(timeline, 24h_non_all_day_starting_mid_day) {
  const time_t midnight_march_3_utc = 1425340800;
  TimelineItem all_day_item = {
    .header = {
      .id =
          {0x29, 0xac, 0xd8, 0xb5, 0x09, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x03, 0x64, 0xd0, 0x5b, 0x9b,
           0xc2},
      .timestamp = midnight_march_3_utc,
      .duration = PBL_MIN_PER_DAY,
      .type = TimelineItemTypePin,
      .layout = LayoutIdTest,
      .all_day = 0, // this is a non-all-day event spanning 24h
    },
  };

  pbl_test_assert(timeline_add(&all_day_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  const time_t time_21_00_march_1_pst = 1425272400;
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        time_21_00_march_1_pst),
                     0);
  const time_t midnight_march_2_pst = 1425283200;

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &all_day_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &all_day_item.header.id));
  pbl_test_assert(!state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_3_utc);
  pbl_test_assert_eq(state.node->duration, 8 * PBL_MIN_PER_HOUR);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst);

  // day 2
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &all_day_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &all_day_item.header.id));
  pbl_test_assert(!state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_3_utc + PBL_SEC_PER_DAY);
  pbl_test_assert_eq(state.node->duration, 0);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst + PBL_SEC_PER_DAY);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 2 deletes
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
}

PBL_TEST(timeline, 24h_non_all_day_starting_midnight) {
  const time_t midnight_march_2_pst = 1425283200;
  TimelineItem all_day_item = {
    .header = {
      .id =
          {0x29, 0xac, 0xd8, 0xb5, 0x09, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x03, 0x64, 0xd0, 0x5b, 0x9b,
           0xc2},
      .timestamp = midnight_march_2_pst,
      .duration = PBL_MIN_PER_DAY,
      .type = TimelineItemTypePin,
      .layout = LayoutIdTest,
      .all_day = 0, // this is a non-all-day event spanning 24h
    },
  };

  pbl_test_assert(timeline_add(&all_day_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  const time_t time_21_00_march_1_pst = 1425272400;
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        time_21_00_march_1_pst),
                     0);

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &all_day_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &all_day_item.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_2_pst);
  pbl_test_assert_eq(state.node->duration, PBL_MIN_PER_DAY);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 1 delete
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
}

PBL_TEST(timeline, all_day_multiday) {
  TimelineItem multiday_item = {
    .header =
        {
          .id =
              {0x29, 0xac, 0xd8, 0xb5, 0x9, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x3, 0x64, 0xd0, 0x5b,
               0x9b, 0xc2},
          .parent_id = {},
          .timestamp = 1425254400, // midnight March 2 2015 UTC
          .duration = 4 * PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .layout = LayoutIdTest,
          .all_day = 1,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  };

  pbl_test_assert(timeline_add(&multiday_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  // 1425272400 is 21:00 March 1 2015 PST
  pbl_test_assert_eq(
      timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture, 1425272400), 0);
  time_t midnight_march_2_pst = 1425283200;

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &multiday_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &multiday_item.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_2_pst);
  pbl_test_assert_eq(state.node->duration, PBL_MIN_PER_DAY);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst);

  // day 2
  pbl_test_assert(iter_next(&iterator));
  pbl_test_assert(uuid_equal(&state.pin.header.id, &multiday_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &multiday_item.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_2_pst + PBL_SEC_PER_DAY);
  pbl_test_assert_eq(state.node->duration, PBL_MIN_PER_DAY);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst + PBL_SEC_PER_DAY);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 4 deletes
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &multiday_item.header.id));
}

PBL_TEST(timeline, all_day_ios_bug) {
  TimelineItem item = {
    .header =
        {
          .id =
              {0x29, 0xac, 0xd8, 0xb5, 0x9, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x3, 0x64, 0xd0, 0x5b,
               0x9b, 0xc2},
          .parent_id = {},
          .timestamp = 1430236800, // 9am Apr 28, 2015 PDT
          .duration = PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .layout = LayoutIdTest,
          .all_day = 1,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  };

  pbl_test_assert_eq(pin_db_flush(), 0);
  pbl_test_assert(timeline_add(&item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        1430236800 - 60 * 60),
                     0);
  const time_t midnight_apr_28_pst = 1430208000;

  pbl_test_assert_eq(state.node->timestamp, midnight_apr_28_pst);
}

PBL_TEST(timeline, all_day_ios_bug_2) {
  TimelineItem item = {
    .header =
        {
          .id =
              {0x29, 0xac, 0xd8, 0xb5, 0x9, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x3, 0x64, 0xd0, 0x5b,
               0x9b, 0xc2},
          .parent_id = {},
          .timestamp = 1430200800, // 9am Apr 28, 2015 MSK
          .duration = PBL_MIN_PER_DAY,
          .type = TimelineItemTypePin,
          .layout = LayoutIdTest,
          .all_day = 1,
        },
    .attr_list =
        {
          .num_attributes = 0,
          .attributes = nullptr,
        },
    .action_group =
        {
          .num_actions = 0,
          .actions = nullptr,
        },
    .allocated_buffer = nullptr,
  };

  TimezoneInfo moscow_tz = {
    .tm_gmtoff = 3 * 60 * 60, // MSK
  };

  time_util_update_timezone(&moscow_tz, 0, 0);
  pbl_test_assert_eq(pin_db_flush(), 0);
  pbl_test_assert(timeline_add(&item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        1430200800 - 60 * 60),
                     0);
  const time_t midnight_apr_28_msk = 1430168400;

  pbl_test_assert_eq(state.node->timestamp, midnight_apr_28_msk);
}

PBL_TEST(timeline, 0_duration_all_day) {
  const time_t midnight_march_3_utc = 1425340800;
  TimelineItem all_day_item = {
    .header = {
      .id =
          {0x29, 0xac, 0xd8, 0xb5, 0x09, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x03, 0x64, 0xd0, 0x5b, 0x9b,
           0xc2},
      .timestamp = midnight_march_3_utc,
      .duration = 0,
      .type = TimelineItemTypePin,
      .layout = LayoutIdTest,
      .all_day = 1,
    },
  };

  pbl_test_assert(timeline_add(&all_day_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  const time_t time_21_00_march_1_pst = 1425272400;
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        time_21_00_march_1_pst),
                     0);
  const time_t midnight_march_3_pst = 1425369600;

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &all_day_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &all_day_item.header.id));
  pbl_test_assert(state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_3_pst);
  pbl_test_assert_eq(state.node->duration, PBL_MIN_PER_DAY);
  pbl_test_assert_eq(state.current_day, midnight_march_3_pst);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 1 delete
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
}

PBL_TEST(timeline, 0_duration) {
  const time_t midnight_march_3_utc = 1425340800;
  TimelineItem all_day_item = {
    .header = {
      .id =
          {0x29, 0xac, 0xd8, 0xb5, 0x09, 0xc7, 0x4c, 0x31, 0xbf, 0x6f, 0x03, 0x64, 0xd0, 0x5b, 0x9b,
           0xc2},
      .timestamp = midnight_march_3_utc,
      .duration = 0,
      .type = TimelineItemTypePin,
      .layout = LayoutIdTest,
      .all_day = 0,
    },
  };

  pbl_test_assert(timeline_add(&all_day_item));

  Iterator iterator = {};
  TimelineIterState state = {};
  TimelineNode *head = nullptr;

  pbl_test_assert_eq(timeline_init(&head), 0);
  const time_t time_21_00_march_1_pst = 1425272400;
  pbl_test_assert_eq(timeline_iter_init(&iterator, &state, &head, TimelineIterDirectionFuture,
                                        time_21_00_march_1_pst),
                     0);
  const time_t midnight_march_2_pst = 1425283200;

  // day 1
  pbl_test_assert(uuid_equal(&state.pin.header.id, &all_day_item.header.id));
  pbl_test_assert(uuid_equal(&state.node->id, &all_day_item.header.id));
  pbl_test_assert(!state.node->all_day);
  pbl_test_assert_eq(state.node->timestamp, midnight_march_3_utc);
  pbl_test_assert_eq(state.node->duration, 0);
  pbl_test_assert_eq(state.current_day, midnight_march_2_pst);

  // no more
  pbl_test_assert(!iter_next(&iterator));

  // 1 delete
  pbl_test_assert(timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
  pbl_test_assert(!timeline_iter_remove_node_with_id(&head, &all_day_item.header.id));
}

// A pin gets a node per day, so many long pins can need more than the heap of the app has
PBL_TEST(timeline, list_stops_when_out_of_memory) {
  for (int i = 0; i < 3; i++) {
    TimelineItem item = {
      .header = {
        .id = {0x70, i},
        .timestamp = 1425312000,
        .duration = UINT16_MAX,
        .type = TimelineItemTypePin,
        .layout = LayoutIdTest,
      },
    };
    pbl_test_assert(timeline_add(&item));
  }

  // No node fits: the list stays empty
  TimelineNode *head = nullptr;
  const int num_allocs = fake_pbl_malloc_num_net_allocs();
  fake_malloc_set_largest_free_block(sizeof(TimelineNode) - 1);
  pbl_test_assert_eq(timeline_init(&head), 0);
  fake_malloc_set_largest_free_block(~0);
  pbl_test_assert(head == nullptr);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), num_allocs);

  // With memory, each pin has a node for each of the 48 days it touches
  pbl_test_assert_eq(timeline_init(&head), 0);
  pbl_test_assert_eq(list_count((ListNode *)head), 3 * 48);
  while (head) {
    timeline_iter_remove_node(&head, head);
  }
}
