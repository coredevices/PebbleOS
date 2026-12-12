/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/services/notifications/ancs/ancs_notifications_util.h>
#include <pebble/services/notifications/ancs/nexmo.h>
#include <pebble/services/timeline/attributes_actions.h>

// Stubs
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
extern const char *NEXMO_REAUTH_STRING;

static AttributeList *s_expected_attributes = nullptr;
static TimelineItemActionGroup *s_expected_actions = nullptr;
static bool s_performed_store = false;

int ios_notif_pref_db_store_prefs(const uint8_t *app_id, int length, AttributeList *attr_list,
                                  TimelineItemActionGroup *action_group) {
  const int buf_size = 256;
  uint8_t buf1[buf_size];
  uint8_t buf2[buf_size];
  attributes_actions_serialize_payload(attr_list, action_group, buf1, buf_size);
  attributes_actions_serialize_payload(s_expected_attributes, s_expected_actions, buf2, buf_size);
  pbl_test_assert_mem_eq(
      buf1, buf2,
      attributes_actions_get_serialized_payload_size(s_expected_attributes, s_expected_actions));

  s_performed_store = true;
  return 0;
}

static uint32_t s_expected_uid = 0;
static bool s_performed_dismiss = false;

void ancs_perform_action(uint32_t notification_uid, uint8_t action_id) {
  pbl_test_assert_eq(notification_uid, s_expected_uid);
  pbl_test_assert_eq(action_id, PBL_BT_ANCS_ACTION_NEGATIVE);
  s_performed_dismiss = true;
}

PBL_TEST_SETUP(nexmo) {
  s_expected_attributes = nullptr;
  s_expected_actions = nullptr;
  s_performed_store = false;
  s_expected_uid = UINT32_MAX;
  s_performed_dismiss = false;
}

PBL_TEST_TEARDOWN(nexmo) {
}

PBL_TEST(nexmo, is_reuath_sms) {
  uint8_t expected_app_id_buf[128];
  struct pbl_bt_ancs_attr *expected_app_id = (struct pbl_bt_ancs_attr *)&expected_app_id_buf;
  expected_app_id->len = strlen(IOS_SMS_APP_ID);
  memcpy(expected_app_id->value, IOS_SMS_APP_ID, strlen(IOS_SMS_APP_ID));

  char valid_message[128];
  strcpy(valid_message, "possible preamble ");
  strcat(valid_message, NEXMO_REAUTH_STRING);
  strcat(valid_message, " possible postamble");

  uint8_t expected_message_buf[128];
  struct pbl_bt_ancs_attr *expected_message = (struct pbl_bt_ancs_attr *)&expected_message_buf;
  expected_message->len = strlen(valid_message);
  memcpy(expected_message->value, valid_message, strlen(valid_message));

  uint8_t bad_app_id_buf[128];
  struct pbl_bt_ancs_attr *bad_app_id = (struct pbl_bt_ancs_attr *)&bad_app_id_buf;
  bad_app_id->len = strlen(IOS_MAIL_APP_ID);
  memcpy(bad_app_id->value, IOS_MAIL_APP_ID, strlen(IOS_MAIL_APP_ID));

  const char *bad_string = "Phil was here";
  uint8_t bad_message_buf[128];
  struct pbl_bt_ancs_attr *bad_message = (struct pbl_bt_ancs_attr *)&bad_message_buf;
  bad_message->len = strlen(bad_string);
  memcpy(bad_message->value, bad_string, strlen(bad_string));

  pbl_test_assert(nexmo_is_reauth_sms(expected_app_id, expected_message));
  pbl_test_assert(!nexmo_is_reauth_sms(bad_app_id, expected_message));
  pbl_test_assert(!nexmo_is_reauth_sms(expected_app_id, bad_message));
  pbl_test_assert(!nexmo_is_reauth_sms(bad_app_id, bad_message));
}

PBL_TEST(nexmo, handle_reuath_sms) {
  // UID
  const uint32_t uid = 42;
  s_expected_uid = uid;

  // App ID
  uint8_t app_id_buf[128];
  struct pbl_bt_ancs_attr *app_id = (struct pbl_bt_ancs_attr *)&app_id_buf;
  app_id->len = strlen(IOS_SMS_APP_ID);
  memcpy(app_id->value, IOS_SMS_APP_ID, strlen(IOS_SMS_APP_ID));

  // Message
  char valid_message[128];
  strcpy(valid_message, "possible preamble ");
  strcat(valid_message, NEXMO_REAUTH_STRING);
  strcat(valid_message, " possible postamble");

  uint8_t message_buf[128];
  struct pbl_bt_ancs_attr *message = (struct pbl_bt_ancs_attr *)&message_buf;
  message->len = strlen(valid_message);
  memcpy(message->value, valid_message, strlen(valid_message));

  // Existing prefs
  iOSNotifPrefs existing_prefs = {
    .attr_list = {
      .num_attributes = 3,
      .attributes = (Attribute[]){
        {.id = AttributeIdTitle, .cstring = "Title"},
        {.id = AttributeIdBody, .cstring = "Body"},
        {.id = AttributeIdAppName, .cstring = "Awesome"},
      },
    },
  };

  // Make sure that the prefs we store are the existing ones + the reauth msg
  AttributeList expected_attr_list = {
    .num_attributes = 4,
    .attributes = (Attribute[]){
      {.id = AttributeIdTitle, .cstring = "Title"},
      {.id = AttributeIdBody, .cstring = "Body"},
      {.id = AttributeIdAppName, .cstring = "Awesome"},
      {.id = AttributeIdAuthCode, .cstring = valid_message},
    },
  };
  s_expected_attributes = &expected_attr_list;

  nexmo_handle_reauth_sms(uid, app_id, message, &existing_prefs);
  pbl_test_assert(s_performed_store);
  pbl_test_assert(s_performed_dismiss);
}
