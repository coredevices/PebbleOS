/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdlib.h>

#include <pbl/bluetooth/ancs.h>
#include <pbl/pp/send.h>

#include <pbl_test.h>
#include <pebble/services/notifications/ancs/ancs_item.h>
#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/notifications/ancs/ancs_notifications_util.h>

// Test Data
///////////////////////////////////////////////////////////
#include "test_data.h"

// Stubs
///////////////////////////////////////////////////////////
#include "stubs_common.h"

// Externs
///////////////////////////////////////////////////////////

// Fakes / Helpers
///////////////////////////////////////////////////////////
#include <fake_pfs.h>
#include <fake_spi_flash.h>

static const struct pbl_bt_ancs_notif s_notif = {.category = PBL_BT_ANCS_CATEGORY_SOCIAL};

// Command and notification UID.
#define RESPONSE_HEADER_LENGTH 5

//! Finds the attributes of a response to Get Notification Attributes.
//! @return Whether it has all those every phone answers with.
static bool prv_get_attr_ptrs(const uint8_t *data, size_t length,
                              const struct pbl_bt_ancs_attr *attrs[]) {
  static const uint8_t ids[ANCS_NOTIF_ATTR_COUNT] = {
    [ANCS_NOTIF_ATTR_POSITIVE_ACTION_LABEL] = PBL_BT_ANCS_NOTIF_ATTR_POSITIVE_ACTION_LABEL,
    [ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL] = PBL_BT_ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL,
    [ANCS_NOTIF_ATTR_APP_ID] = PBL_BT_ANCS_NOTIF_ATTR_APP_IDENTIFIER,
    [ANCS_NOTIF_ATTR_TITLE] = PBL_BT_ANCS_NOTIF_ATTR_TITLE,
    [ANCS_NOTIF_ATTR_SUBTITLE] = PBL_BT_ANCS_NOTIF_ATTR_SUBTITLE,
    [ANCS_NOTIF_ATTR_MESSAGE] = PBL_BT_ANCS_NOTIF_ATTR_MESSAGE,
    [ANCS_NOTIF_ATTR_DATE] = PBL_BT_ANCS_NOTIF_ATTR_DATE,
  };

  for (size_t offset = 0; offset + sizeof(struct pbl_bt_ancs_attr) <= length;) {
    struct pbl_bt_ancs_attr *attr = (struct pbl_bt_ancs_attr *)&data[offset];

    offset += sizeof(struct pbl_bt_ancs_attr) + attr->len;
    pbl_test_assert(offset <= length);
    for (int i = 0; i < ANCS_NOTIF_ATTR_COUNT; i++) {
      if (ids[i] == attr->id) {
        attrs[i] = attr;
      }
    }
  }

  for (int i = ANCS_NOTIF_ATTR_APP_ID; i < ANCS_NOTIF_ATTR_COUNT; i++) {
    if (attrs[i] == nullptr) {
      return false;
    }
  }
  return true;
}

static const uint8_t *s_expected_send_data = nullptr;
static bool s_sent_action = false;

void main_work_call(void (*callback)(void *data), void *data) {
}

bool pbl_sys_work_call(void (*callback)(void *data), void *data) {
  return true;
}

bool pbl_pp_session_has_capability(const struct pbl_pp_session *session,
                                   enum pbl_pp_capability capability) {
  return false;
}

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  if (s_expected_send_data == nullptr) {
    return -EAGAIN;
  }

  if (endpoint_id != PBL_PP_ENDPOINT_TIMELINE_ACTION) {
    return -EAGAIN;
  }

  pbl_test_assert_mem_eq(s_expected_send_data, data, length);
  s_sent_action = true;
  return 0;
}

static void prv_support_sms_replies(void) {
  // Store the preference in our DB
  char *key = "com.apple.MobileSMS";
  int key_len = strlen(key);
  const int num_attributes = 0;
  const int num_actions = 1;
  const int action_id = 12;
  const int reply_action_attrs = 2; // Title + Emoji

  uint8_t val[] = {
    0,
    0,
    0,
    0, // Flags (unused for now)
    num_attributes,
    num_actions,
    action_id,
    TimelineItemActionTypeAncsResponse, // 0x0D
    reply_action_attrs,
    AttributeIdTitle,
    0x05,
    0x00, // Length
    0x52,
    0x65,
    0x70,
    0x6c,
    0x79, // "Reply"
    AttributeIdEmojiSupported,
    0x01,
    0x00, // Length
    0x01, // "Supported"
  };
  int val_len = sizeof(val);
  ios_notif_pref_db_insert((uint8_t *)key, key_len, (void *)&val, val_len);
}

static void prv_support_sms_replies_no_emoji(void) {
  // Store the preference in our DB
  char *key = "com.apple.MobileSMS";
  int key_len = strlen(key);
  const int num_attributes = 0;
  const int num_actions = 1;
  const int action_id = 12;
  const int reply_action_attrs = 2; // Title + Emoji

  uint8_t val[] = {
    0,
    0,
    0,
    0, // Flags (unused for now)
    num_attributes,
    num_actions,
    action_id,
    TimelineItemActionTypeAncsResponse, // 0x0D
    reply_action_attrs,
    AttributeIdTitle,
    0x05,
    0x00, // Length
    0x52,
    0x65,
    0x70,
    0x6c,
    0x79, // "Reply"
    AttributeIdEmojiSupported,
    0x01,
    0x00, // Length
    0x00, // "Not supported"
  };
  int val_len = sizeof(val);
  ios_notif_pref_db_insert((uint8_t *)key, key_len, (void *)&val, val_len);
}

// Tests
///////////////////////////////////////////////////////////
PBL_TEST_SETUP(ancs_pebble_actions) {
  s_expected_send_data = nullptr;
  s_sent_action = false;

  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
}

PBL_TEST_TEARDOWN(ancs_pebble_actions) {
}

PBL_TEST(ancs_pebble_actions, test_sms_reply) {
  prv_support_sms_replies();

  const struct pbl_bt_ancs_attr *notif_attributes[ANCS_NOTIF_ATTR_COUNT] = {};
  const struct pbl_bt_ancs_attr *app_attrs[ANCS_APP_ATTR_COUNT] = {};

  const size_t header_len = RESPONSE_HEADER_LENGTH;
  bool error = false;
  const bool complete = prv_get_attr_ptrs(
      s_sms_ancs_data + header_len, PBL_ARRAY_SIZE(s_sms_ancs_data) - header_len, notif_attributes);

  pbl_test_assert(complete);
  pbl_test_assert(!error);

  time_t timestamp = 0;
  ANCSAppMetadata app_metadata = {};
  const struct pbl_bt_ancs_attr *app_id = notif_attributes[ANCS_NOTIF_ATTR_APP_ID];
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs(app_id->value, app_id->len);
  TimelineItem *notif = ancs_item_create_and_populate(notif_attributes, app_attrs, &app_metadata,
                                                      notif_prefs, timestamp, &s_notif);

  pbl_test_assert(notif);
  pbl_test_assert_eq(notif->action_group.num_actions, 2);
  pbl_test_assert_eq(notif->action_group.actions[0].type, TimelineItemActionTypeAncsNegative);
  TimelineItemAction *response_action = &notif->action_group.actions[1];
  pbl_test_assert_eq(response_action->type, TimelineItemActionTypeAncsResponse);
  pbl_test_assert_eq(response_action->attr_list.num_attributes, 2);
  pbl_test_assert_eq(response_action->attr_list.attributes[0].id, AttributeIdTitle);
  pbl_test_assert_str_eq(response_action->attr_list.attributes[0].cstring, "Reply");
  pbl_test_assert_eq(response_action->attr_list.attributes[1].id, AttributeIdEmojiSupported);
  pbl_test_assert_eq(response_action->attr_list.attributes[1].uint8, 1);

  s_expected_send_data = s_sms_action_data;
  timeline_actions_invoke_action(&notif->action_group.actions[1], notif, nullptr /*complete_cb*/,
                                 nullptr /*cb_data*/);
  pbl_test_assert(s_sent_action);
}

PBL_TEST(ancs_pebble_actions, test_sms_reply_no_emoji) {
  prv_support_sms_replies_no_emoji();

  const struct pbl_bt_ancs_attr *notif_attributes[ANCS_NOTIF_ATTR_COUNT] = {};
  const struct pbl_bt_ancs_attr *app_attrs[ANCS_APP_ATTR_COUNT] = {};

  const size_t header_len = RESPONSE_HEADER_LENGTH;
  bool error = false;
  const bool complete = prv_get_attr_ptrs(
      s_sms_ancs_data + header_len, PBL_ARRAY_SIZE(s_sms_ancs_data) - header_len, notif_attributes);

  pbl_test_assert(complete);
  pbl_test_assert(!error);

  time_t timestamp = 0;
  ANCSAppMetadata app_metadata = {};
  const struct pbl_bt_ancs_attr *app_id = notif_attributes[ANCS_NOTIF_ATTR_APP_ID];
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs(app_id->value, app_id->len);
  TimelineItem *notif = ancs_item_create_and_populate(notif_attributes, app_attrs, &app_metadata,
                                                      notif_prefs, timestamp, &s_notif);

  pbl_test_assert(notif);
  pbl_test_assert_eq(notif->action_group.num_actions, 2);
  pbl_test_assert_eq(notif->action_group.actions[0].type, TimelineItemActionTypeAncsNegative);
  TimelineItemAction *response_action = &notif->action_group.actions[1];
  pbl_test_assert_eq(response_action->type, TimelineItemActionTypeAncsResponse);
  pbl_test_assert_eq(response_action->attr_list.num_attributes, 2);
  pbl_test_assert_eq(response_action->attr_list.attributes[0].id, AttributeIdTitle);
  pbl_test_assert_str_eq(response_action->attr_list.attributes[0].cstring, "Reply");
  pbl_test_assert_eq(response_action->attr_list.attributes[1].id, AttributeIdEmojiSupported);
  pbl_test_assert_eq(response_action->attr_list.attributes[1].uint8, 0);

  s_expected_send_data = s_sms_action_data;
  timeline_actions_invoke_action(&notif->action_group.actions[1], notif, nullptr /*complete_cb*/,
                                 nullptr /*cb_data*/);
  pbl_test_assert(s_sent_action);
}

PBL_TEST(ancs_pebble_actions, test_sms_replies_unsupported) {
  prv_support_sms_replies();

  const struct pbl_bt_ancs_attr *notif_attributes[ANCS_NOTIF_ATTR_COUNT] = {};
  const struct pbl_bt_ancs_attr *app_attrs[ANCS_APP_ATTR_COUNT] = {};

  const size_t header_len = RESPONSE_HEADER_LENGTH;
  bool error = false;
  const bool complete = prv_get_attr_ptrs(
      s_sms_ancs_data + header_len, PBL_ARRAY_SIZE(s_sms_ancs_data) - header_len, notif_attributes);

  pbl_test_assert(complete);
  pbl_test_assert(!error);

  time_t timestamp = 0;
  ANCSAppMetadata app_metadata = {};

  TimelineItem *item = ancs_item_create_and_populate(notif_attributes, app_attrs, &app_metadata,
                                                     nullptr, timestamp, &s_notif);

  pbl_test_assert(item);
  pbl_test_assert_eq(item->action_group.num_actions, 1);
  pbl_test_assert_eq(item->action_group.actions[0].type, TimelineItemActionTypeAncsNegative);
}

PBL_TEST(ancs_pebble_actions, test_group_sms) {
  prv_support_sms_replies();

  const struct pbl_bt_ancs_attr *notif_attributes[ANCS_NOTIF_ATTR_COUNT] = {};
  const struct pbl_bt_ancs_attr *app_attrs[ANCS_APP_ATTR_COUNT] = {};

  const size_t header_len = RESPONSE_HEADER_LENGTH;
  bool error = false;
  const bool complete =
      prv_get_attr_ptrs(s_group_sms_ancs_data + header_len,
                        PBL_ARRAY_SIZE(s_group_sms_ancs_data) - header_len, notif_attributes);

  pbl_test_assert(complete);
  pbl_test_assert(!error);

  time_t timestamp = 0;
  ANCSAppMetadata app_metadata = {};
  const struct pbl_bt_ancs_attr *app_id = notif_attributes[ANCS_NOTIF_ATTR_APP_ID];
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs(app_id->value, app_id->len);
  TimelineItem *item = ancs_item_create_and_populate(notif_attributes, app_attrs, &app_metadata,
                                                     notif_prefs, timestamp, &s_notif);

  pbl_test_assert(item);

  pbl_test_assert_eq(item->action_group.num_actions, 2);
  pbl_test_assert_eq(item->action_group.actions[0].type, TimelineItemActionTypeAncsNegative);
  pbl_test_assert_eq(item->action_group.actions[1].type, TimelineItemActionTypeAncsResponse);
}

// A reminder with a dismiss action, as reminder_db hands it out
static TimelineItem prv_create_reminder(void) {
  TimelineItemAction dismiss = {
    .id = 0,
    .type = TimelineItemActionTypeDismiss,
    .attr_list = {
      .num_attributes = 1,
      .attributes = &(Attribute){.id = AttributeIdTitle, .cstring = "Dismiss"}
    },
  };
  TimelineItemActionGroup action_group = {.num_actions = 1, .actions = &dismiss};
  AttributeList attr_list = {
    .num_attributes = 1,
    .attributes = &(Attribute){.id = AttributeIdTitle, .cstring = "Milk"}
  };
  TimelineItem *created = timeline_item_create_with_attributes(
      0, 0, TimelineItemTypeReminder, LayoutIdReminder, &attr_list, &action_group);
  pbl_test_assert(created);
  TimelineItem reminder = *created;
  created->allocated_buffer = nullptr;
  timeline_item_destroy(created);
  return reminder;
}

PBL_TEST(ancs_pebble_actions, update_dismiss_action_without_negative_action) {
  // The notification has a negative action: it replaces the dismiss action
  const uint8_t clear_bytes[] = {
    PBL_BT_ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL, 5, 0, 'C', 'l', 'e', 'a', 'r'
  };
  const struct pbl_bt_ancs_attr *clear = (const struct pbl_bt_ancs_attr *)clear_bytes;
  TimelineItem reminder = prv_create_reminder();
  ancs_item_update_dismiss_action(&reminder, 42, clear);
  pbl_test_assert_eq(reminder.action_group.actions[0].type, TimelineItemActionTypeAncsNegative);
  pbl_test_assert_eq(
      attribute_get_uint32(&reminder.action_group.actions[0].attr_list, AttributeIdAncsId, 0), 42);
  timeline_item_free_allocated_buffer(&reminder);

  // It has none, the attribute being optional: the dismiss action stays
  reminder = prv_create_reminder();
  ancs_item_update_dismiss_action(&reminder, 42, nullptr);
  pbl_test_assert_eq(reminder.action_group.actions[0].type, TimelineItemActionTypeDismiss);
  timeline_item_free_allocated_buffer(&reminder);

  // Or an empty one, in a heap block of its exact size
  struct pbl_bt_ancs_attr *empty = malloc(sizeof(*empty));
  *empty = (struct pbl_bt_ancs_attr){.id = PBL_BT_ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL};
  reminder = prv_create_reminder();
  ancs_item_update_dismiss_action(&reminder, 42, empty);
  pbl_test_assert_eq(reminder.action_group.actions[0].type, TimelineItemActionTypeDismiss);
  timeline_item_free_allocated_buffer(&reminder);
  free(empty);
}

// void test_ancs_pebble_actions__test_email(void) {
// const struct pbl_bt_ancs_attr *notif_attributes[ANCS_NOTIF_ATTR_COUNT] = {};
// const struct pbl_bt_ancs_attr *app_attrs[ANCS_APP_ATTR_COUNT] = {};

// const size_t header_len = RESPONSE_HEADER_LENGTH;
// bool error = false;
// const bool complete = ancs_util_get_attr_ptrs(s_email_ancs_data + header_len,
//                                               PBL_ARRAY_SIZE(s_email_ancs_data) - header_len,
//                                               s_fetched_notif_attributes,
//                                               ANCS_NOTIF_ATTR_COUNT,
//                                               notif_attributes,
//                                               &error);

// pbl_test_assert(complete);
// pbl_test_assert(!error);

// time_t timestamp = 0;
// ANCSAppMetadata app_metadata = {};
// TimelineItem *item = ancs_item_create_and_populate(notif_attributes,
//                                                    app_attrs,
//                                                    &app_metadata,
//                                                    timestamp,
//                                                    ANCSProperty_None);

// pbl_test_assert_eq(item->action_group.num_actions, 1);
// pbl_test_assert_eq(item->action_group.actions[0].type, TimelineItemActionTypeAncsNegative);

// No e-mail actions yet

// TimelineItemAction *response_action = &item->action_group.actions[1];
// pbl_test_assert_eq(response_action->type, TimelineItemActionTypeAncsResponse);
// pbl_test_assert_eq(response_action->attr_list.num_attributes, 3);
// pbl_test_assert_eq(response_action->attr_list.attributes[0].id, AttributeIdTitle);
// pbl_test_assert_str_eq(response_action->attr_list.attributes[0].cstring, "Reply");
// pbl_test_assert_eq(response_action->attr_list.attributes[1].id, AttributeIdSender);
// pbl_test_assert_str_eq(response_action->attr_list.attributes[1].cstring, "Philip G");
// pbl_test_assert_eq(response_action->attr_list.attributes[2].id, AttributeIdiOSAppIdentifier);
// pbl_test_assert_str_eq(response_action->attr_list.attributes[2].cstring, "com.apple.MobileSMS");

// s_expected_send_data = s_email_action_data;
// timeline_invoke_action(item, response_action, &response_action->attr_list);
// pbl_test_assert(s_sent_action);
// }
