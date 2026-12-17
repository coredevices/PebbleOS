/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/item.h>
#include <string.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/notifications/alerts_preferences.h>
#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/phone_call.h>

// Stubs
////////////////////////////////////////////////////////////////

bool chat_db_is_held(const char *app_id, size_t app_id_len, uint32_t now) {
  return false;
}
#include <stubs_uuid.h>

iOSNotifPrefs *ios_notif_pref_db_get_prefs(const uint8_t *app_id, int length) {
  return nullptr;
}

void ios_notif_pref_db_free_prefs(iOSNotifPrefs *prefs) {
  return;
}

void ancs_filtering_record_app(iOSNotifPrefs **app_notif_prefs,
                               const struct pbl_bt_ancs_attr *app_id,
                               const struct pbl_bt_ancs_attr *display_name,
                               const struct pbl_bt_ancs_attr *title) {
}

bool ancs_filtering_is_muted(const iOSNotifPrefs *app_notif_prefs) {
  return false;
}

bool ancs_filtering_matches_rules(const iOSNotifPrefs *app_notif_prefs,
                                  const struct pbl_bt_ancs_attr *title,
                                  const struct pbl_bt_ancs_attr *subtitle,
                                  const struct pbl_bt_ancs_attr *body) {
  return false;
}

// What the phone was told, see prv_announce_to_phone()
static struct pbl_pp_session *s_system_session = (struct pbl_pp_session *)1;
static struct pbl_pp_send_buffer *s_send_buffer = (struct pbl_pp_send_buffer *)2;
static uint16_t s_sent_endpoint;
static uint8_t s_sent[300];
static size_t s_sent_len;
static int s_sent_count;

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_system_session;
}

struct pbl_pp_send_buffer *pbl_pp_send_buffer_begin(struct pbl_pp_session *session,
                                                    uint16_t endpoint_id, size_t length,
                                                    uint32_t timeout_ms) {
  if (!session) {
    return nullptr;
  }
  s_sent_endpoint = endpoint_id;
  s_sent_len = 0;
  return s_send_buffer;
}

bool pbl_pp_send_buffer_write(struct pbl_pp_send_buffer *sb, const uint8_t *data, size_t length) {
  memcpy(&s_sent[s_sent_len], data, length);
  s_sent_len += length;
  return true;
}

void pbl_pp_send_buffer_end(struct pbl_pp_send_buffer *sb) {
  s_sent_count++;
}

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_notification_storage.h>

static time_t s_now;
time_t pbl_realtime(void) {
  return s_now;
}

uint64_t pbl_uptime_ticks(void) {
  return 0;
}

static PebblePhoneEvent s_last_phone_event;
static int s_num_phone_events;

void phone_call_service_put_event(const PebblePhoneEvent *event) {
  s_last_phone_event = *event;
  s_num_phone_events++;
}

PBL_TEST_SETUP(ancs_notifications) {
  s_now = 1;
  fake_notification_storage_reset();
  s_system_session = (struct pbl_pp_session *)1;
  s_sent_count = 0;
  s_sent_len = 0;
  s_last_phone_event = (PebblePhoneEvent){};
  s_num_phone_events = 0;
}

PBL_TEST_TEARDOWN(ancs_notifications) {
}

PBL_TEST(ancs_notifications, handle_phone_call_message) {
  const uint8_t app_id[] = {
    0x00, 21,  0x00, 'c', 'o', 'm', '.', 'a', 'p', 'p', 'l', 'e',
    '.',  'm', 'o',  'b', 'i', 'l', 'e', 'p', 'h', 'o', 'n', 'e',
  };
  const uint8_t title[] = {
    0x01,
    23,
    0x00,
    // Add some formatting modifiers before and after. iOS 10 seems to be sending phone numbers with
    // them now.
    0xe2,
    0x80,
    0xad,
    '+',
    '1',
    ' ',
    '(',
    '5',
    '1',
    '0',
    ')',
    ' ',
    '4',
    '4',
    '4',
    '-',
    '3',
    '3',
    '3',
    '3',
    0xe2,
    0x80,
    0xac,
  };
  const uint8_t subtitle[] = {
    0x02, 8, 0x00, 'P', 'e', 'b', 'b', 'l', 'e', 'H', 'Q',
  };
  const uint8_t message[] = {
    0x03, 13, 0x00, 'I', 'n', 'c', 'o', 'm', 'i', 'n', 'g', ' ', 'C', 'a', 'l', 'l',
  };
  const uint8_t date[] = {
    0x05,
    0x00,
    0x00,
  };
  const uint8_t positive_action[] = {
    0x06, 6, 0x00, 'A', 'n', 's', 'w', 'e', 'r',
  };
  const uint8_t negative_action[] = {
    0x07, 7, 0x00, 'D', 'e', 'c', 'l', 'i', 'n', 'e',
  };

  const struct pbl_bt_ancs_attr *notif_attributes[] = {
    [ANCS_NOTIF_ATTR_APP_ID] = (struct pbl_bt_ancs_attr *)&app_id,
    [ANCS_NOTIF_ATTR_TITLE] = (struct pbl_bt_ancs_attr *)&title,
    [ANCS_NOTIF_ATTR_SUBTITLE] = (struct pbl_bt_ancs_attr *)&subtitle,
    [ANCS_NOTIF_ATTR_MESSAGE] = (struct pbl_bt_ancs_attr *)&message,
    [ANCS_NOTIF_ATTR_DATE] = (struct pbl_bt_ancs_attr *)&date,
    [ANCS_NOTIF_ATTR_POSITIVE_ACTION_LABEL] = (struct pbl_bt_ancs_attr *)&positive_action,
    [ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL] = (struct pbl_bt_ancs_attr *)&negative_action,
  };

  const uint8_t app_display_name[] = {
    0x00, 5, 0x0, 'P', 'h', 'o', 'n', 'e',
  };

  const struct pbl_bt_ancs_attr *app_attributes[] = {
    [ANCS_APP_ATTR_DISPLAY_NAME] = (struct pbl_bt_ancs_attr *)&app_display_name,
  };

  const struct pbl_bt_ancs_notif notif = {
    .uid = 37,
    .category = PBL_BT_ANCS_CATEGORY_INCOMING_CALL,
  };

  ancs_notifications_handle_message(&notif, false, notif_attributes, app_attributes);

  // We just processed an incoming phone call event, there better be a phone event put!
  pbl_test_assert(s_num_phone_events > 0);
  pbl_test_assert_eq(s_last_phone_event.type, PhoneEventType_Incoming);
  pbl_test_assert_eq(s_last_phone_event.source, PhoneCallSource_ANCS);
}

static bool s_recovered;

static const uint8_t s_fake_app_id[] = {
  0x00, 17,  0x00, 'c', 'o', 'm', '.', 't', 'e', 's',
  't',  's', '.',  'F', 'a', 'k', 'e', 'A', 'p', 'p',
};
static const uint8_t s_beeper_app_id[] = {
  0x00, 21,  0x00, 'c', 'o', 'm', '.', 'a', 'u', 't', 'o', 'm',
  'a',  't', 't',  'i', 'c', '.', 'b', 'e', 'e', 'p', 'e', 'r',
};
static const uint8_t *s_app_id = s_fake_app_id;

static void prv_send_social_message(uint32_t uid, uint8_t flags) {
  const uint8_t *app_id = s_app_id;
  static const uint8_t title[] = {
    0x01, 5, 0x00, 'T', 'i', 't', 'l', 'e',
  };
  static const uint8_t subtitle[] = {
    0x02,
    0x00,
    0x00,
  };
  static const uint8_t message[] = {
    0x03, 5, 0x00, 'H', 'e', 'l', 'l', 'o',
  };
  static const uint8_t date[] = {
    0x05,
    0x00,
    0x00,
  };
  static const uint8_t positive_action[] = {
    0x06,
    0x00,
    0x00,
  };
  static const uint8_t negative_action[] = {
    0x07,
    0x00,
    0x00,
  };

  const struct pbl_bt_ancs_attr *notif_attributes[] = {
    [ANCS_NOTIF_ATTR_APP_ID] = (struct pbl_bt_ancs_attr *)app_id,
    [ANCS_NOTIF_ATTR_TITLE] = (struct pbl_bt_ancs_attr *)&title,
    [ANCS_NOTIF_ATTR_SUBTITLE] = (struct pbl_bt_ancs_attr *)&subtitle,
    [ANCS_NOTIF_ATTR_MESSAGE] = (struct pbl_bt_ancs_attr *)&message,
    [ANCS_NOTIF_ATTR_DATE] = (struct pbl_bt_ancs_attr *)&date,
    [ANCS_NOTIF_ATTR_POSITIVE_ACTION_LABEL] = (struct pbl_bt_ancs_attr *)&positive_action,
    [ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL] = (struct pbl_bt_ancs_attr *)&negative_action,
  };

  static const uint8_t app_display_name[] = {
    0x00, 7, 0x0, 'F', 'a', 'k', 'e', 'A', 'p', 'p',
  };

  const struct pbl_bt_ancs_attr *app_attributes[] = {
    [ANCS_APP_ATTR_DISPLAY_NAME] = (struct pbl_bt_ancs_attr *)&app_display_name,
  };

  const struct pbl_bt_ancs_notif notif = {
    .uid = uid,
    .flags = flags,
    .category = PBL_BT_ANCS_CATEGORY_SOCIAL,
  };

  ancs_notifications_handle_message(&notif, s_recovered, notif_attributes, app_attributes);
}

PBL_TEST(ancs_notifications, tells_phone_app_id_of_new_notifications) {
  prv_send_social_message(40, 0);
  pbl_test_assert_eq(s_sent_count, 1);
  pbl_test_assert_eq(s_sent_endpoint, PBL_PP_ENDPOINT_ANCS_EVENT);
  const uint8_t expected[] = {0x01, 17, 'c', 'o', 'm', '.', 't', 'e', 's', 't', 's',
                              '.',  'F', 'a', 'k', 'e', 'A', 'p', 'p'};
  pbl_test_assert_eq(s_sent_len, sizeof(expected));
  pbl_test_assert_mem_eq(s_sent, expected, sizeof(expected));

  // Not for notifications recovered after a reconnection: the phone app is catching up anyway
  s_recovered = true;
  prv_send_social_message(41, 0);
  s_recovered = false;
  pbl_test_assert_eq(s_sent_count, 1);

  // Nor without a phone app connected
  s_system_session = nullptr;
  prv_send_social_message(42, 0);
  pbl_test_assert_eq(s_sent_count, 1);
}

PBL_TEST(ancs_notifications, silent_property_sets_silent_header) {
  // Force the "update existing" path so the stored item is captured by the fake storage
  fake_notification_storage_set_existing_ancs_notification(&(Uuid)UUID_SYSTEM, UINT32_MAX);

  // Without the silent flag the stored notification is not marked silent
  prv_send_social_message(37, 0);
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);
  pbl_test_assert_eq(fake_notification_storage_get_last_notification()->header.silent, 0);

  // With the silent flag the stored notification is marked silent
  prv_send_social_message(38, PBL_BT_ANCS_FLAG_SILENT);
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 2);
  pbl_test_assert_eq(fake_notification_storage_get_last_notification()->header.silent, 1);
  pbl_test_assert_eq(fake_notification_storage_get_last_notification()->header.ancs_notif, 1);
}

static int prv_count_open_chat_actions(const TimelineItem *item) {
  int n = 0;
  for (int i = 0; i < item->action_group.num_actions; i++) {
    const TimelineItemAction *action = &item->action_group.actions[i];
    if (action->type == TimelineItemActionTypeOpenChat) {
      pbl_test_assert_str_eq(attribute_get_string(&action->attr_list, AttributeIdTitle, ""),
                        "Open chat");
      n++;
    }
  }
  return n;
}

PBL_TEST(ancs_notifications, beeper_notifications_open_chat) {
  fake_notification_storage_set_existing_ancs_notification(&(Uuid)UUID_SYSTEM, UINT32_MAX);

  s_app_id = s_beeper_app_id;
  prv_send_social_message(50, 0);
  s_app_id = s_fake_app_id;
  pbl_test_assert_eq(prv_count_open_chat_actions(fake_notification_storage_get_last_notification()),
                    1);

  prv_send_social_message(51, 0);
  pbl_test_assert_eq(prv_count_open_chat_actions(fake_notification_storage_get_last_notification()),
                    0);
}

static void prv_send_custom_message(uint32_t uid, const char *app_id_str,
                                    const char *title_str, const char *msg_str) {
  uint8_t app_id_buf[64];
  const size_t app_id_len = strlen(app_id_str);
  pbl_test_assert(app_id_len <= sizeof(app_id_buf) - 3);
  app_id_buf[0] = 0x00;
  app_id_buf[1] = (uint8_t)(app_id_len & 0xff);
  app_id_buf[2] = (uint8_t)(app_id_len >> 8);
  memcpy(&app_id_buf[3], app_id_str, app_id_len);

  uint8_t title_buf[128];
  const size_t title_len = strlen(title_str);
  pbl_test_assert(title_len <= sizeof(title_buf) - 3);
  title_buf[0] = 0x01;
  title_buf[1] = (uint8_t)(title_len & 0xff);
  title_buf[2] = (uint8_t)(title_len >> 8);
  memcpy(&title_buf[3], title_str, title_len);

  uint8_t msg_buf[128];
  const size_t msg_len = strlen(msg_str);
  pbl_test_assert(msg_len <= sizeof(msg_buf) - 3);
  msg_buf[0] = 0x03;
  msg_buf[1] = (uint8_t)(msg_len & 0xff);
  msg_buf[2] = (uint8_t)(msg_len >> 8);
  memcpy(&msg_buf[3], msg_str, msg_len);

  static const uint8_t subtitle[] = {0x02, 0x00, 0x00};
  static const uint8_t date[] = {0x05, 0x00, 0x00};
  static const uint8_t empty_action[] = {0x06, 0x00, 0x00};
  static const uint8_t app_display_name[] = {0x00, 9, 0x00, 'S', 'h', 'o', 'r', 't', 'c', 'u', 't', 's'};

  const struct pbl_bt_ancs_attr *notif_attributes[] = {
    [ANCS_NOTIF_ATTR_APP_ID] = (struct pbl_bt_ancs_attr *)app_id_buf,
    [ANCS_NOTIF_ATTR_TITLE] = (struct pbl_bt_ancs_attr *)title_buf,
    [ANCS_NOTIF_ATTR_SUBTITLE] = (struct pbl_bt_ancs_attr *)&subtitle,
    [ANCS_NOTIF_ATTR_MESSAGE] = (struct pbl_bt_ancs_attr *)msg_buf,
    [ANCS_NOTIF_ATTR_DATE] = (struct pbl_bt_ancs_attr *)&date,
    [ANCS_NOTIF_ATTR_POSITIVE_ACTION_LABEL] = (struct pbl_bt_ancs_attr *)&empty_action,
    [ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL] = (struct pbl_bt_ancs_attr *)&empty_action,
  };
  const struct pbl_bt_ancs_attr *app_attributes[] = {
    [ANCS_APP_ATTR_DISPLAY_NAME] = (struct pbl_bt_ancs_attr *)&app_display_name,
  };
  const struct pbl_bt_ancs_notif notif = {
    .uid = uid,
    .category = PBL_BT_ANCS_CATEGORY_OTHER,
  };
  ancs_notifications_handle_message(&notif, false, notif_attributes, app_attributes);
}

PBL_TEST(ancs_notifications, ignores_shortcuts_automation_rollups) {
  fake_notification_storage_set_existing_ancs_notification(&(Uuid)UUID_SYSTEM, UINT32_MAX);

  // Background automation rollups from Shortcuts are muted (with or without trailing punctuation)
  prv_send_custom_message(60, "com.apple.shortcuts", "Shortcuts",
                          "3 automations recently ran in the background.");
  prv_send_custom_message(61, "com.apple.shortcuts", "Shortcuts",
                          "1 automation recently ran in the background");
  prv_send_custom_message(62, "com.apple.shortcuts", "Shortcuts", "Running your automation");
  // iOS 15+ puts "Running your automation" in the title and the trigger description in the body
  prv_send_custom_message(63, "com.apple.shortcuts", "Running your automation",
                          "When I get an email or notification");
  prv_send_custom_message(64, "com.apple.shortcuts", "deine Automation l\xc3\xa4" "uft",
                          "Wenn Pebble benachrichtigt");
  prv_send_custom_message(65, "com.apple.shortcuts",
                          "\xe3\x82\xaa\xe3\x83\xbc\xe3\x83\x88\xe3\x83\xa1\xe3\x83\xbc\xe3\x82\xb7\xe3\x83\xa7\xe3\x83\xb3\xe3\x82\x92\xe5\xae\x9f\xe8\xa1\x8c\xe4\xb8\xad",
                          "Pebble");
  prv_send_custom_message(66, "com.apple.shortcuts", "Shortcuts",
                          "2 automatisations ont \xc3\xa9" "t\xc3\xa9 ex\xc3\xa9" "cut\xc3\xa9" "es r\xc3\xa9" "cemment en arri\xc3\xa8" "re-plan.");
  prv_send_custom_message(67, "coredevices.coreapp", "Pebble", "Pebble Chat sync");
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 0);

  // Regular user-facing Shortcuts notifications still come through
  prv_send_custom_message(68, "com.apple.shortcuts", "Shortcuts", "Tea is ready");
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);

  // Non-Shortcuts apps mentioning background automations still come through
  prv_send_custom_message(69, "com.tests.FakeApp", "FakeApp",
                          "3 automations recently ran in the background.");
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 2);
}

PBL_TEST(ancs_notifications, handle_phone_call_removed) {
  const uint32_t uid = 5;
  const struct pbl_bt_ancs_notif notif = {
    .uid = uid,
    .event = PBL_BT_ANCS_EVENT_REMOVED,
    .category = PBL_BT_ANCS_CATEGORY_INCOMING_CALL,
  };

  ancs_notifications_handle_notification_removed(&notif);
  pbl_test_assert_eq(s_num_phone_events, 1);
  pbl_test_assert_eq(s_last_phone_event.type, PhoneEventType_Hide);
  pbl_test_assert_eq(s_last_phone_event.source, PhoneCallSource_ANCS);
  pbl_test_assert_eq(s_last_phone_event.call_identifier, uid);

  // Make sure that having a matching notification in notif_db still results in a call hide event
  fake_notification_storage_set_existing_ancs_notification(&(Uuid)UUID_SYSTEM, uid);
  ancs_notifications_handle_notification_removed(&notif);
  pbl_test_assert_eq(s_num_phone_events, 2);
  pbl_test_assert_eq(s_last_phone_event.type, PhoneEventType_Hide);
  pbl_test_assert_eq(s_last_phone_event.source, PhoneCallSource_ANCS);
  pbl_test_assert_eq(s_last_phone_event.call_identifier, uid);
}
