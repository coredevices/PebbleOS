/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>

#include <pbl_test.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/timeline/timeline_actions.h>

// Test Data
///////////////////////////////////////////////////////////
#include "test_data.h"

static TimelineItemAction s_reply_action = {
  .id = 0,
  .type = TimelineItemActionTypeResponse,
  .attr_list = (AttributeList){
    .num_attributes = 1, .attributes = (Attribute[1]){{.id = AttributeIdTitle, .cstring = "Reply"}}
  }
};

// Stubs
///////////////////////////////////////////////////////////
#include "stubs_common.h"

#include <fake_sys_work.h>

// Externs
///////////////////////////////////////////////////////////

typedef struct ActionResultData ActionResultData;
extern ActionResultData *prv_invoke_action(ActionMenu *action_menu,
                                           const TimelineItemAction *action,
                                           const TimelineItem *pin, const char *label);

// Fakes / Helpers
///////////////////////////////////////////////////////////
static const uint8_t *s_expected_send_data = nullptr;
static bool s_sent_action = false;
static size_t s_sent_length = 0;
static bool s_window_state_supported = false;
static int s_send_count;

#define MAX_LAUNCHER_CALLBACKS 4
static struct {
  void (*callback)(void *data);
  void *data;
} s_launcher_callbacks[MAX_LAUNCHER_CALLBACKS];
static int s_num_launcher_callbacks;

void main_work_call(void (*callback)(void *data), void *data) {
  pbl_test_assert(s_num_launcher_callbacks < MAX_LAUNCHER_CALLBACKS);
  s_launcher_callbacks[s_num_launcher_callbacks].callback = callback;
  s_launcher_callbacks[s_num_launcher_callbacks].data = data;
  s_num_launcher_callbacks++;
}

static void prv_run_launcher_callback(void) {
  pbl_test_assert(s_num_launcher_callbacks > 0);
  void (*callback)(void *data) = s_launcher_callbacks[0].callback;
  void *data = s_launcher_callbacks[0].data;
  s_num_launcher_callbacks--;
  memmove(&s_launcher_callbacks[0], &s_launcher_callbacks[1],
          s_num_launcher_callbacks * sizeof(s_launcher_callbacks[0]));
  callback(data);
}

static TimelineItemAction s_dismiss_action = {
  .id = 1,
  .type = TimelineItemActionTypeDismiss,
};

bool notification_storage_get(const Uuid *id, TimelineItem *item_out) {
  *item_out = (TimelineItem){
    .header =
        {
          .id = *id,
          .parent_id = UUID_NOTIFICATIONS_DATA_SOURCE,
          .type = TimelineItemTypeNotification,
        },
    .action_group = {.num_actions = 1, .actions = &s_dismiss_action},
  };
  return true;
}

bool pbl_pp_session_has_capability(const struct pbl_pp_session *session,
                                   enum pbl_pp_capability capability) {
  return s_window_state_supported && capability == PBL_PP_CAP_NOTIFICATION_WINDOW_STATE;
}

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  s_send_count++;
  if (s_expected_send_data == nullptr) {
    return -EAGAIN;
  }

  if (endpoint_id != PBL_PP_ENDPOINT_TIMELINE_ACTION) {
    return -EAGAIN;
  }

  pbl_test_assert_mem_eq(s_expected_send_data, data, length);
  s_sent_action = true;
  s_sent_length = length;
  return 0;
}

extern const struct pbl_pp_endpoint pbl_pp_endpoint_0x2cb0;

static int s_num_action_results;

void notifications_handle_notification_action_result(
    PebbleSysNotificationActionResult *action_result) {
  s_num_action_results++;
  pbl_free(action_result);
}

// Hands the endpoint an exact-size heap copy, so that a read past the message is caught
static void prv_receive_exact_size(const uint8_t *msg, size_t length) {
  uint8_t *copy = malloc(length);
  memcpy(copy, msg, length);
  pbl_pp_endpoint_0x2cb0.handler(nullptr, copy, length);
  free(copy);
}

// Setup
/////////////////////////
PBL_TEST_SETUP(timeline_actions) {
  s_expected_send_data = nullptr;
  s_sent_action = false;
  s_sent_length = 0;
  s_window_state_supported = false;
  s_send_count = 0;
  s_num_launcher_callbacks = 0;
  s_num_action_results = 0;
}

PBL_TEST_TEARDOWN(timeline_actions) {
  fake_sys_work_callbacks_cleanup();
}

// Tests
///////////////////////////

// Tests a regular response to a notification
PBL_TEST(timeline_actions, response) {
  const TimelineItem item = {
    .attr_list =
        (AttributeList){
          .num_attributes = 5,
          .attributes =
              (Attribute[5]){
                {.id = AttributeIdTitle, .cstring = "Ian Graham"},
                {.id = AttributeIdBody, .cstring = "this is a test notification"},
                {.id = AttributeIdIconTiny, .uint32 = TIMELINE_RESOURCE_GENERIC_SMS},
                {.id = AttributeIdBgColor, .uint8 = GColorIslamicGreenARGB8}
              }
        },
    .action_group = (TimelineItemActionGroup){.num_actions = 1, .actions = &s_reply_action}
  };

  s_expected_send_data = s_sms_reply_action_data;
  prv_invoke_action(nullptr, &item.action_group.actions[0], &item, "Yo, what's up?");
  pbl_test_assert(s_sent_action);
}

// Tests that we send the required data for the Send Text app and reply to call features
PBL_TEST(timeline_actions, send_text) {
  const TimelineItem item = {
    .header = {.id = UUID_SEND_SMS},
    .attr_list =
        (AttributeList){
          .num_attributes = 2,
          .attributes =
              (Attribute[2]){
                {.id = AttributeIdSender, .cstring = "555-123-4567"},
                {.id = AttributeIdiOSAppIdentifier, .cstring = "com.pebble.android.phone"}
              }
        },
    .action_group = (TimelineItemActionGroup){.num_actions = 1, .actions = &s_reply_action}
  };

  s_expected_send_data = s_send_text_data;
  prv_invoke_action(nullptr, &item.action_group.actions[0], &item, "Yo, what's up?");
  pbl_test_assert(s_sent_action);
}

PBL_TEST(timeline_actions, displayed_item) {
  const Uuid id = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                   0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10};
  const uint8_t expected[] = {0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                              0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10};
  s_window_state_supported = true;
  s_expected_send_data = expected;
  timeline_action_endpoint_send_displayed_item(&id);
  pbl_test_assert(s_sent_action);
  pbl_test_assert_eq(s_sent_length, sizeof(expected));
}

PBL_TEST(timeline_actions, nothing_displayed) {
  const uint8_t expected[] = {0x04, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                              0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
  s_window_state_supported = true;
  s_expected_send_data = expected;
  timeline_action_endpoint_send_displayed_item(nullptr);
  pbl_test_assert(s_sent_action);
  pbl_test_assert_eq(s_sent_length, sizeof(expected));
}

PBL_TEST(timeline_actions, displayed_item_needs_phone_support) {
  const uint8_t expected[] = {0x04};
  s_expected_send_data = expected;
  timeline_action_endpoint_send_displayed_item(nullptr);
  pbl_test_assert(!s_sent_action);
}

// Dismiss all sends one dismiss at a time from the background work queue, never from Main.
PBL_TEST(timeline_actions, dismiss_all_sends_from_sys_work) {
  NotificationInfo notifications[3];
  for (unsigned int i = 0U; i < PBL_ARRAY_SIZE(notifications); i++) {
    notifications[i] = (NotificationInfo){.type = NotificationMobile, .id = {.byte0 = i + 1U}};
  }

  timeline_actions_dismiss_all(notifications, PBL_ARRAY_SIZE(notifications), nullptr, nullptr,
                               nullptr);

  for (unsigned int i = 0U; i < PBL_ARRAY_SIZE(notifications); i++) {
    pbl_test_assert_eq(s_send_count, i);
    pbl_test_assert_eq(list_count(s_sys_work_callback_head), 2);
    pbl_test_assert_eq(s_num_launcher_callbacks, 0);

    fake_sys_work_callbacks_invoke(1);
    pbl_test_assert_eq(s_send_count, i + 1);

    fake_sys_work_callbacks_invoke(1);
    pbl_test_assert_eq(s_num_launcher_callbacks, 1);
    prv_run_launcher_callback();
  }

  pbl_test_assert_eq(s_send_count, PBL_ARRAY_SIZE(notifications));
  pbl_test_assert_eq(list_count(s_sys_work_callback_head), 0);
  pbl_test_assert_eq(s_num_launcher_callbacks, 0);
}

PBL_TEST(timeline_actions, truncated_phone_response_is_ignored) {
  // Response and action response to an item, with no attributes and no actions
  uint8_t response[] = {0x11, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 0x00, 0};
  uint8_t action_response[] = {0x12, 1,  2,  3,  4,  5,  6,  7,    8, 9,
                               10,   11, 12, 13, 14, 15, 16, 0x00, 0, 0};

  // Whole, they are handed on
  prv_receive_exact_size(response, sizeof(response));
  pbl_test_assert_eq(s_num_action_results, 1);
  prv_receive_exact_size(action_response, sizeof(action_response));
  pbl_test_assert_eq(s_num_action_results, 2);

  // Without their attribute and action counts, they are not
  prv_receive_exact_size(response, sizeof(response) - 1);
  prv_receive_exact_size(action_response, sizeof(action_response) - 1);
  prv_receive_exact_size(action_response, sizeof(action_response) - 2);
  pbl_test_assert_eq(s_num_action_results, 2);

  // Nor when they announce attributes that are not there
  response[sizeof(response) - 1] = 1;
  prv_receive_exact_size(response, sizeof(response));
  action_response[sizeof(action_response) - 2] = 1;
  prv_receive_exact_size(action_response, sizeof(action_response));
  pbl_test_assert_eq(s_num_action_results, 2);
}
