/* SPDX-FileCopyrightText: 2026 Aliaksandr Karnilovich */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_pbl_malloc.h>
#include <pbl_test.h>
#include <pebble/apps/system/notifications_history.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/timeline.h>

static NotificationHistory s_history;
static bool s_dismissal_sync;

bool alerts_preferences_get_notification_dismissal_sync(void) {
  return s_dismissal_sync;
}

const char *attribute_get_string(const AttributeList *attr_list, AttributeId id,
                                 char *default_value) {
  for (uint8_t i = 0; i < attr_list->num_attributes; i++) {
    if (attr_list->attributes[i].id == id) {
      return attr_list->attributes[i].cstring;
    }
  }
  return default_value;
}

bool timeline_item_is_ancs_notif(const TimelineItem *item) {
  return item->header.ancs_notif;
}

// The conversation module's card code, unused here
void notification_storage_iterate_strings_after(
    time_t item_cutoff, AttributeList *attr_list, size_t buffer_size,
    bool (*iter_callback)(void *data, const CommonTimelineItemHeader *header,
                          const TimelineItem *item),
    void *data) {
}

static Uuid prv_id(uint8_t value) {
  return UuidMake(value, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
}

static void prv_add_attribute(uint8_t id, time_t timestamp, AttributeId attribute_id,
                              const char *value) {
  static const Uuid s_android_notifications_source = UUID_NOTIFICATIONS_DATA_SOURCE;
  Attribute attribute = {
    .id = attribute_id,
    .cstring = (char *)value,
  };
  TimelineItem item = {
    .header =
        {
          .id = prv_id(id),
          .parent_id = s_android_notifications_source,
          .timestamp = timestamp,
          .type = TimelineItemTypeNotification,
        },
    .attr_list = {
      .num_attributes = value ? 1 : 0,
      .attributes = value ? &attribute : nullptr,
    },
  };
  notifications_history_add_item(&s_history, &item);
}

static void prv_add(uint8_t id, time_t timestamp, const char *sender) {
  prv_add_attribute(id, timestamp, AttributeIdSender, sender);
}

static void prv_add_ios(uint8_t id, time_t timestamp, const char *sender) {
  Attribute sender_attribute = {
    .id = AttributeIdSender,
    .cstring = (char *)sender,
  };
  TimelineItem item = {
    .header =
        {
          .id = prv_id(id),
          .timestamp = timestamp,
          .type = TimelineItemTypeNotification,
          .ancs_notif = true,
        },
    .attr_list = {
      .num_attributes = sender ? 1 : 0,
      .attributes = sender ? &sender_attribute : nullptr,
    },
  };
  notifications_history_add_item(&s_history, &item);
}

static void prv_add_ios_message(uint8_t id, time_t timestamp, const char *app, const char *group,
                                const char *person) {
  Attribute attributes[] = {
    {.id = AttributeIdSender, .cstring = (char *)person},
    {.id = AttributeIdTitle, .cstring = (char *)person},
    {.id = AttributeIdSubtitle, .cstring = (char *)(group ?: "")},
    {.id = AttributeIdiOSAppIdentifier, .cstring = (char *)app},
  };
  TimelineItem item = {
    .header =
        {
          .id = prv_id(id),
          .timestamp = timestamp,
          .type = TimelineItemTypeNotification,
          .ancs_notif = true,
        },
    .attr_list = {
      .num_attributes = 4,
      .attributes = attributes,
    },
  };
  notifications_history_add_item(&s_history, &item);
}

static NotificationHistoryRow *prv_row(uint16_t index) {
  return notifications_history_get_row(&s_history, index);
}

static void prv_assert_id(const Uuid *id, uint8_t expected) {
  Uuid expected_id = prv_id(expected);
  pbl_test_assert(uuid_equal(id, &expected_id));
}

PBL_TEST_SETUP(notifications_history) {
  fake_pbl_malloc_clear_tracking();
  s_dismissal_sync = false;
  notifications_history_init(&s_history, true, 0);
}

PBL_TEST_TEARDOWN(notifications_history) {
  notifications_history_deinit(&s_history);
  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
}

PBL_TEST(notifications_history, same_sender_forms_one_group) {
  prv_add(1, 100, "Anna");
  prv_add(2, 200, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert(prv_row(0)->is_group);
  pbl_test_assert_eq(prv_row(0)->group.count, 2);
  pbl_test_assert(notifications_history_row_is_collapsed_group(prv_row(0)));
  pbl_test_assert(notifications_history_has_collapsed_groups(&s_history));
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Anna");
  prv_assert_id(notifications_history_row_get_latest_id(prv_row(0)), 2);
}

PBL_TEST(notifications_history, single_message_is_not_collapsed_group) {
  prv_add(1, 100, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert(!notifications_history_row_is_collapsed_group(prv_row(0)));
  pbl_test_assert(!notifications_history_has_collapsed_groups(&s_history));
  prv_assert_id(notifications_history_row_get_latest_id(prv_row(0)), 1);
}

PBL_TEST(notifications_history, different_senders_form_separate_groups) {
  prv_add(1, 100, "Anna");
  prv_add(2, 200, "Bob");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Bob");
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "Anna");
  pbl_test_assert(!notifications_history_row_is_collapsed_group(prv_row(0)));
  pbl_test_assert(!notifications_history_row_is_collapsed_group(prv_row(1)));
}

PBL_TEST(notifications_history, title_is_used_when_sender_is_missing) {
  prv_add_attribute(1, 100, AttributeIdTitle, "Anna");
  prv_add_attribute(2, 200, AttributeIdTitle, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Anna");
  pbl_test_assert_eq(prv_row(0)->group.count, 2);
}

PBL_TEST(notifications_history, title_conversation_prefix_groups_messages) {
  prv_add_attribute(1, 100, AttributeIdTitle, "PG | Elite: Aloha");
  prv_add_attribute(2, 200, AttributeIdTitle, "PG | Elite: Yeuhen");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "PG | Elite");
  pbl_test_assert_eq(prv_row(0)->group.count, 2);
}

PBL_TEST(notifications_history, sender_attribute_is_not_split) {
  prv_add(1, 100, "PG | Elite: Aloha");
  prv_add(2, 200, "PG | Elite: Yeuhen");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "PG | Elite: Yeuhen");
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "PG | Elite: Aloha");
}

PBL_TEST(notifications_history, body_is_not_used_as_group_key) {
  prv_add_attribute(1, 100, AttributeIdBody, "Same body");
  prv_add_attribute(2, 200, AttributeIdBody, "Same body");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert(!prv_row(0)->is_group);
  pbl_test_assert(!prv_row(1)->is_group);
}

PBL_TEST(notifications_history, groups_and_members_are_newest_first) {
  prv_add(1, 300, "Anna");
  prv_add(2, 100, "Anna");
  prv_add(3, 200, "Anna");
  prv_add(4, 250, "Bob");

  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Anna");
  NotificationHistoryMember *member = prv_row(0)->group.members;
  prv_assert_id(&member->entry.id, 1);
  member = (NotificationHistoryMember *)list_get_next(&member->node);
  prv_assert_id(&member->entry.id, 3);
  member = (NotificationHistoryMember *)list_get_next(&member->node);
  prv_assert_id(&member->entry.id, 2);
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "Bob");
}

PBL_TEST(notifications_history, equal_timestamps_use_insertion_order) {
  prv_add(1, 100, "Anna");
  prv_add(2, 100, "Anna");

  NotificationHistoryMember *member = prv_row(0)->group.members;
  prv_assert_id(&member->entry.id, 2);
  member = (NotificationHistoryMember *)list_get_next(&member->node);
  prv_assert_id(&member->entry.id, 1);
}

PBL_TEST(notifications_history, missing_sender_and_ios_non_messages_remain_individual) {
  prv_add(1, 100, nullptr);
  prv_add(2, 200, "   ");
  prv_add_ios(3, 300, nullptr);
  prv_add_ios(4, 400, nullptr);

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 4);
  for (uint16_t i = 0; i < 4; i++) {
    pbl_test_assert(!prv_row(i)->is_group);
    prv_assert_id(&prv_row(i)->notification.id, 4 - i);
  }
}

PBL_TEST(notifications_history, ios_calls_are_not_grouped_with_messages) {
  prv_add_ios_message(1, 100, "com.apple.MobileSMS", nullptr, "Anna");
  prv_add_ios_message(2, 200, "com.apple.mobilephone", nullptr, "Anna");
  prv_add_ios_message(3, 300, "com.apple.mobilephone", nullptr, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 3);
  for (uint16_t i = 0; i < 3; i++) {
    pbl_test_assert(!notifications_history_row_is_collapsed_group(prv_row(i)));
  }
}

PBL_TEST(notifications_history, ios_mms_groups_with_the_persons_messages) {
  prv_add_ios_message(1, 100, "com.apple.MobileSMS", nullptr, "Anna");
  // An MMS carries only Sender and the app
  Attribute attributes[] = {
    {.id = AttributeIdSender, .cstring = "Anna"},
    {.id = AttributeIdiOSAppIdentifier, .cstring = "com.apple.MobileSMS"},
  };
  TimelineItem item = {
    .header =
        {.id = prv_id(2),
         .timestamp = 200,
         .type = TimelineItemTypeNotification,
         .ancs_notif = true},
    .attr_list = {.num_attributes = 2, .attributes = attributes},
  };
  notifications_history_add_item(&s_history, &item);

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert_eq(prv_row(0)->group.count, 2);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Anna");
}

PBL_TEST(notifications_history, sender_whitespace_is_trimmed_without_case_folding) {
  prv_add(1, 100, " Anna ");
  prv_add(2, 200, "Anna");
  prv_add(3, 300, "anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "anna");
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "Anna");
  pbl_test_assert_eq(prv_row(1)->group.count, 2);
}

PBL_TEST(notifications_history, removing_notifications_updates_and_removes_group) {
  prv_add(1, 100, "Anna");
  prv_add(2, 300, "Anna");
  prv_add(3, 200, "Bob");

  Uuid id = prv_id(2);
  pbl_test_assert(notifications_history_remove(&s_history, &id));
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Bob");
  pbl_test_assert_eq(prv_row(1)->group.count, 1);
  pbl_test_assert(!notifications_history_row_is_collapsed_group(prv_row(1)));
  pbl_test_assert(!notifications_history_has_collapsed_groups(&s_history));
  prv_assert_id(notifications_history_row_get_latest_id(prv_row(1)), 1);

  id = prv_id(1);
  pbl_test_assert(notifications_history_remove(&s_history, &id));
  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Bob");
}

PBL_TEST(notifications_history, mixed_grouped_and_individual_notifications) {
  prv_add(1, 100, "Anna");
  prv_add(2, 400, nullptr);
  prv_add(3, 300, "Anna");
  prv_add(4, 200, "Bob");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 3);
  prv_assert_id(&prv_row(0)->notification.id, 2);
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "Anna");
  pbl_test_assert_eq(prv_row(1)->group.count, 2);
  pbl_test_assert_str_eq(prv_row(2)->group.sender, "Bob");
}

PBL_TEST(notifications_history, disabled_preserves_storage_iteration_order) {
  notifications_history_deinit(&s_history);
  notifications_history_init(&s_history, false, 0);

  CommonTimelineItemHeader first = {
    .id = prv_id(1),
    .timestamp = 300,
  };
  CommonTimelineItemHeader second = {
    .id = prv_id(2),
    .timestamp = 100,
  };
  CommonTimelineItemHeader third = {
    .id = prv_id(3),
    .timestamp = 200,
  };
  notifications_history_add_header(&s_history, &first);
  notifications_history_add_header(&s_history, &second);
  notifications_history_add_header(&s_history, &third);

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 3);
  prv_assert_id(&prv_row(0)->notification.id, 3);
  prv_assert_id(&prv_row(1)->notification.id, 2);
  prv_assert_id(&prv_row(2)->notification.id, 1);
}

PBL_TEST(notifications_history, only_notifications_within_range_are_grouped) {
  notifications_history_deinit(&s_history);
  notifications_history_init(&s_history, true, 1000);

  prv_add(1, 900, "Anna");
  prv_add(2, 1000, "Anna");
  prv_add(3, 1100, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert(prv_row(0)->is_group);
  pbl_test_assert_eq(prv_row(0)->group.count, 2);
  prv_assert_id(notifications_history_row_get_latest_id(prv_row(0)), 3);
  pbl_test_assert(!prv_row(1)->is_group);
  prv_assert_id(&prv_row(1)->notification.id, 1);
}

static void prv_add_acted_on_headers(void) {
  notifications_history_deinit(&s_history);
  notifications_history_init(&s_history, false, 0);

  CommonTimelineItemHeader kept = {
    .id = prv_id(1),
    .timestamp = 100,
  };
  CommonTimelineItemHeader actioned = {
    .id = prv_id(2),
    .timestamp = 200,
    .status = TimelineItemStatusActioned,
  };
  CommonTimelineItemHeader dismissed = {
    .id = prv_id(3),
    .timestamp = 300,
    .status = TimelineItemStatusDismissed,
  };
  notifications_history_add_header(&s_history, &kept);
  notifications_history_add_header(&s_history, &actioned);
  notifications_history_add_header(&s_history, &dismissed);
}

PBL_TEST(notifications_history, actioned_and_dismissed_notifications_are_skipped) {
  s_dismissal_sync = true;
  prv_add_acted_on_headers();

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  prv_assert_id(&prv_row(0)->notification.id, 1);
}

PBL_TEST(notifications_history, actioned_and_dismissed_notifications_kept_without_sync) {
  prv_add_acted_on_headers();

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 3);
}

PBL_TEST(notifications_history, actioned_and_dismissed_notifications_are_not_grouped) {
  s_dismissal_sync = true;
  Attribute sender = {
    .id = AttributeIdSender,
    .cstring = "Anna",
  };
  TimelineItem item = {
    .header =
        {
          .id = prv_id(3),
          .timestamp = 300,
          .type = TimelineItemTypeNotification,
          .status = TimelineItemStatusDismissed,
        },
    .attr_list = {
      .num_attributes = 1,
      .attributes = &sender,
    },
  };

  prv_add(1, 100, "Anna");
  prv_add(2, 200, "Anna");
  notifications_history_add_item(&s_history, &item);
  item.header.id = prv_id(4);
  item.header.timestamp = 400;
  item.header.status = TimelineItemStatusActioned;
  notifications_history_add_item(&s_history, &item);

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 1);
  pbl_test_assert(prv_row(0)->is_group);
  pbl_test_assert_eq(prv_row(0)->group.count, 2);
  prv_assert_id(notifications_history_row_get_latest_id(prv_row(0)), 2);
}

PBL_TEST(notifications_history, ios_messages_group_by_conversation) {
  prv_add_ios_message(1, 100, "net.whatsapp.WhatsApp", "Family", "Anna");
  prv_add_ios_message(2, 200, "net.whatsapp.WhatsApp", "Family", "Ben");
  prv_add_ios_message(3, 300, "net.whatsapp.WhatsApp", nullptr, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert(!notifications_history_row_is_collapsed_group(prv_row(0)));
  pbl_test_assert(notifications_history_row_is_collapsed_group(prv_row(1)));
  pbl_test_assert_eq(prv_row(1)->group.count, 2);
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "Family");
}

PBL_TEST(notifications_history, ios_same_person_in_two_apps_forms_two_groups) {
  prv_add_ios_message(1, 100, "net.whatsapp.WhatsApp", nullptr, "Anna");
  prv_add_ios_message(2, 200, "com.apple.MobileSMS", nullptr, "Anna");
  prv_add_ios_message(3, 300, "net.whatsapp.WhatsApp", nullptr, "Anna");
  prv_add_ios_message(4, 400, "com.apple.MobileSMS", nullptr, "Anna");

  pbl_test_assert_eq(notifications_history_get_row_count(&s_history), 2);
  pbl_test_assert(notifications_history_row_is_collapsed_group(prv_row(0)));
  pbl_test_assert(notifications_history_row_is_collapsed_group(prv_row(1)));
  pbl_test_assert_str_eq(prv_row(0)->group.sender, "Anna");
  pbl_test_assert_str_eq(prv_row(1)->group.sender, "Anna");
}
