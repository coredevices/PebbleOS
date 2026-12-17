/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/apps/system/timeline/model.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/phone_call_util.h>
#include <pebble/services/timeline/timeline.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pbl_malloc.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <pebble/services/time.h>

static TimezoneInfo tz = {
  .tm_gmtoff = -8 * 60 * 60, // PST
};

// Stubs
////////////////////////////////////////////////////////////////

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

void main_work_call(void (*callback)(void *data), void *data) {
}

void timeline_pin_window_push_modal(TimelineItem *item) {
}

const PebbleProcessMd *timeline_get_app_info(void) {
  return nullptr;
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

// Setup
/////////////////////////

PBL_TEST_SETUP(timeline_model) {
  fake_spi_flash_init(0, 0x1000000);
  fake_rtc_init(0, 0);
  fake_pfs_mount();
  // Note: creating a settings file is going to result in one malloc for the FD name
  pin_db_init();
  time_util_update_timezone(&tz, 0, 0);
  fake_pbl_malloc_clear_tracking();
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(s_items); ++i) {
    pbl_test_assert_eq(pin_db_insert_item(&s_items[i]), 0);
  }
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
}

PBL_TEST_TEARDOWN(timeline_model) {
}

// Tests
///////////////////////////

static int s_correct_order[] = {0, 4, 5, 2, 1, 3};

PBL_TEST(timeline_model, future) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  timeline_model_init(first_time, &model);

  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[0]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[1]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(0));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(1));

  int new_idx;
  bool has_next;
  pbl_test_assert(timeline_model_iter_next(&new_idx, &has_next));
  pbl_test_assert(has_next);
  pbl_test_assert_eq(new_idx, 2);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[0]].header.id,
                             &timeline_model_get_iter_state(-1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[1]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(1));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));

  pbl_test_assert(timeline_model_iter_next(&new_idx, &has_next));
  pbl_test_assert(has_next);
  pbl_test_assert_eq(new_idx, 3);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[1]].header.id,
                             &timeline_model_get_iter_state(-1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[3]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(3));

  pbl_test_assert(timeline_model_iter_next(&new_idx, &has_next));
  pbl_test_assert(has_next);
  pbl_test_assert_eq(new_idx, 4);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(-1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[3]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[4]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(3));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(4));

  pbl_test_assert(timeline_model_iter_next(&new_idx, &has_next));
  pbl_test_assert(has_next);
  pbl_test_assert_eq(new_idx, 5);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[3]].header.id,
                             &timeline_model_get_iter_state(-1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[4]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[5]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(4));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(5));

  pbl_test_assert(timeline_model_iter_next(&new_idx, &has_next));
  pbl_test_assert(!has_next);
  pbl_test_assert_eq(timeline_model_get_num_items(), 1);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[4]].header.id,
                             &timeline_model_get_iter_state(-1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[5]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));

  pbl_test_assert(!timeline_model_iter_next(&new_idx, &has_next));
}

PBL_TEST(timeline_model, and_back) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  timeline_model_init(first_time, &model);

  pbl_test_assert(timeline_model_iter_next(nullptr, nullptr));
  pbl_test_assert(timeline_model_iter_next(nullptr, nullptr));
  pbl_test_assert(timeline_model_iter_next(nullptr, nullptr));
  pbl_test_assert(timeline_model_iter_next(nullptr, nullptr));
  pbl_test_assert(timeline_model_iter_next(nullptr, nullptr));
  pbl_test_assert(!timeline_model_iter_next(nullptr, nullptr));

  int new_idx;
  pbl_test_assert(timeline_model_iter_prev(&new_idx, nullptr));
  pbl_test_assert_eq(new_idx, 4);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[4]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[5]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(4));

  pbl_test_assert(timeline_model_iter_prev(&new_idx, nullptr));
  pbl_test_assert_eq(new_idx, 3);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[3]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[4]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[5]].header.id,
                             &timeline_model_get_iter_state(2)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(3));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(4));
  pbl_test_assert(timeline_model_get_iter_state(2) ==
                  timeline_model_get_iter_state_with_timeline_idx(5));

  pbl_test_assert(timeline_model_iter_prev(&new_idx, nullptr));
  pbl_test_assert_eq(new_idx, 2);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[3]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[4]].header.id,
                             &timeline_model_get_iter_state(2)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(3));
  pbl_test_assert(timeline_model_get_iter_state(2) ==
                  timeline_model_get_iter_state_with_timeline_idx(4));

  pbl_test_assert(timeline_model_iter_prev(&new_idx, nullptr));
  pbl_test_assert_eq(new_idx, 1);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[1]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[3]].header.id,
                             &timeline_model_get_iter_state(2)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(1));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));
  pbl_test_assert(timeline_model_get_iter_state(2) ==
                  timeline_model_get_iter_state_with_timeline_idx(3));

  pbl_test_assert(timeline_model_iter_prev(&new_idx, nullptr));
  pbl_test_assert_eq(new_idx, 0);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[0]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[1]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(2)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(0));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(1));
  pbl_test_assert(timeline_model_get_iter_state(2) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));

  pbl_test_assert(!timeline_model_iter_prev(&new_idx, nullptr));
}

PBL_TEST(timeline_model, graceful_delete_middle) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  timeline_model_init(first_time, &model);

  timeline_model_remove(&s_items[s_correct_order[1]].header.id);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[0]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(0));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));
}

PBL_TEST(timeline_model, graceful_delete_first) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  timeline_model_init(first_time, &model);

  timeline_model_remove(&s_items[s_correct_order[0]].header.id);
  pbl_test_assert_eq(timeline_model_get_num_items(), 2);
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[1]].header.id,
                             &timeline_model_get_iter_state(0)->pin.header.id));
  pbl_test_assert(uuid_equal(&s_items[s_correct_order[2]].header.id,
                             &timeline_model_get_iter_state(1)->pin.header.id));
  pbl_test_assert(timeline_model_get_iter_state(0) ==
                  timeline_model_get_iter_state_with_timeline_idx(1));
  pbl_test_assert(timeline_model_get_iter_state(1) ==
                  timeline_model_get_iter_state_with_timeline_idx(2));
}

PBL_TEST(timeline_model, graceful_delete_all) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  timeline_model_init(first_time, &model);

  for (int i = 0; i < PBL_ARRAY_SIZE(s_items); i++) {
    timeline_model_remove(&s_items[i].header.id);
  }
  pbl_test_assert_eq(timeline_model_get_num_items(), 0);
  pbl_test_assert(!timeline_model_iter_next(nullptr, nullptr));
  pbl_test_assert(!timeline_model_iter_prev(nullptr, nullptr));
}

PBL_TEST(timeline_model, is_empty) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  timeline_model_init(first_time, &model);

  pbl_test_assert(!timeline_model_is_empty());

  for (int i = 0; i < PBL_ARRAY_SIZE(s_items); i++) {
    timeline_model_remove(&s_items[i].header.id);
  }

  pbl_test_assert(timeline_model_is_empty());
}

PBL_TEST(timeline_model, is_empty_immediate) {
  TimelineModel model = {};
  model.direction = TimelineIterDirectionFuture;
  time_t first_time = 1421178000;
  // Note: 1421178000 = Tue Jan 13 11:40:00 PST 2015
  for (int i = 0; i < PBL_ARRAY_SIZE(s_items); i++) {
    pin_db_delete((uint8_t *)&s_items[i].header.id, sizeof(TimelineItemId));
  }

  timeline_model_init(first_time, &model);

  pbl_test_assert(timeline_model_is_empty());
}
