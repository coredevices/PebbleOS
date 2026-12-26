/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/bluetooth/clients/ancs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/notifications/ancs/ancs.h>
#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/phone_call_util.h>

// Stubs
///////////////////////////////////////////////////////////

static bool s_hold_main_calls;
static void (*s_held_main_call)(void *data);

// Runs the call at once, unless the test holds it to run it later. Only one may wait.
void main_work_call(void (*callback)(void *data), void *data) {
  if (s_hold_main_calls) {
    pbl_test_assert(s_held_main_call == nullptr);
    s_held_main_call = callback;
    return;
  }
  callback(data);
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  work->fn(work);
  return true;
}

PebblePhoneCaller *phone_call_util_create_caller(const char *number, const char *name) {
  return nullptr;
}

bool chat_db_is_held(const char *app_id, size_t app_id_len, uint32_t now) {
  return false;
}

// Fakes
///////////////////////////////////////////////////////////

#include <fake_gattc_service.h>
#include <fake_kernel_services_notifications.h>
#include <fake_notification_storage.h>
#include <fake_pbl_malloc.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_work.h>

#define ANCS_OP_RESPONSE_TIMEOUT_SECONDS 10

static uint32_t prv_wallclock_work_count(uint32_t unit_s) {
  uint32_t count = 0;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_fake_wallclock_started); i++) {
    if (s_fake_wallclock_started[i] != nullptr &&
        s_fake_wallclock_started[i]->unit_ms == unit_s * 1000U) {
      count++;
    }
  }
  return count;
}

bool shell_prefs_get_language_english(void) {
  return false;
}

static bool s_block_event_callback = false;
EventedTimerID evented_timer_register(uint32_t timeout_ms, bool repeating,
                                      EventedTimerCallback callback, void *callback_data) {
  if (!s_block_event_callback) {
    callback(callback_data);
  }
  return 0;
}

static int s_num_ancs_disconnected;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &ancs_disconnected_chan) {
    s_num_ancs_disconnected++;
  }
}

// Test data
///////////////////////////////////////////////////////////

#include "ancs_test_data.h"

// The characteristics of the service, as the client has them.
enum {
  ChrNotificationSource,
  ChrDataSource,
  ChrControlPoint,
};

enum {
  CommandIDGetNotificationAttributes = 0,
  CommandIDGetAppAttributes = 1,
  CommandIDPerformNotificationAction = 2,
};

//! What the Notification Source notifies.
typedef struct PBL_PACKED {
  uint8_t event_id;
  uint8_t event_flags;
  uint8_t category_id;
  uint8_t category_count;
  uint32_t uid;
} NSNotification;

//! What a Get Notification Attributes command and its response start with.
typedef struct PBL_PACKED {
  uint8_t command_id;
  uint32_t notification_uid;
} GetNotificationAttributesMsg;

#define EventFlagSilent      PBL_BT_ANCS_FLAG_SILENT
#define EventFlagPreExisting PBL_BT_ANCS_FLAG_PRE_EXISTING
#define EventFlagMultiMedia  (1 << 5)

const uint32_t s_invalid_param_uid = 0x12;
const uint32_t s_get_wrong_data_uid = 0xee;

// Helper Functions
///////////////////////////////////////////////////////////

static int s_num_requested_app_attributes;
static int s_num_requested_notif_attributes;
static int s_num_ds_notifications_received;
static bool s_gatt_client_op_write_should_fail_unlimited = false;
static bool s_gatt_client_op_write_should_fail_once = false;

static void prv_fake_receiving_ds_notification(size_t value_length, uint8_t *value) {
  fake_gattc_service_notified(ChrDataSource, value, value_length);
}

static void prv_fake_receiving_ns_notification(size_t value_length, uint8_t *value) {
  fake_gattc_service_notified(ChrNotificationSource, value, value_length);
}

static void prv_send_notification_with_event_flags(const uint8_t *ancs_notification_dict,
                                                   int event_flags) {
  NSNotification ns_notification = {
    .event_id = PBL_BT_ANCS_EVENT_ADDED,
    .event_flags = event_flags,
    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
    .category_count = 1,
    .uid = 1,
  };

  const uint32_t ancs_notification_dict_uid =
      ((GetNotificationAttributesMsg *)ancs_notification_dict)->notification_uid;
  ns_notification.uid = ancs_notification_dict_uid;
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
}

static void prv_send_notification(const uint8_t *ancs_notification_dict) {
  prv_send_notification_with_event_flags(ancs_notification_dict, 0);
}

static uint8_t *prv_serialize_timeline_item(TimelineItem *item, size_t *size_out) {
  size_t payload_size = timeline_item_get_serialized_payload_size(item);
  *size_out = sizeof(SerializedTimelineItemHeader) + payload_size;
  uint8_t *buffer = malloc(*size_out);

  timeline_item_serialize_header(item, (SerializedTimelineItemHeader *)buffer);
  timeline_item_serialize_payload(item, buffer + sizeof(SerializedTimelineItemHeader),
                                  payload_size);

  return buffer;
}

void prv_cmp_last_received_notification(TimelineItem *item) {
  TimelineItem *notification = fake_notification_storage_get_last_notification();
  size_t size1, size2;

  // Clear out the id since it is auto-generated
  memset(&notification->header.id, 0, sizeof(notification->header.id));

  uint8_t *buf1 = prv_serialize_timeline_item(notification, &size1);
  uint8_t *buf2 = prv_serialize_timeline_item(item, &size2);

  pbl_test_assert_eq(size1, size2);
  pbl_test_assert_mem_eq(buf1, buf2, size1);

  free(buf1);
  free(buf2);
}

// What the phone answers to a command written to the Control Point, right away.
static int prv_handle_write(uint8_t chr, const uint8_t *buffer, uint16_t length) {
  pbl_test_assert_eq(chr, ChrControlPoint);

  if (s_gatt_client_op_write_should_fail_once) {
    s_gatt_client_op_write_should_fail_once = false;
    return -EIO;
  }

  if (s_gatt_client_op_write_should_fail_unlimited) {
    return -EIO;
  }

  const uint32_t complete_dict_uid =
      ((GetNotificationAttributesMsg *)s_complete_dict)->notification_uid;
  const uint32_t chunked_dict_uid =
      ((GetNotificationAttributesMsg *)s_chunked_dict_part_one)->notification_uid;
  const uint32_t message_size_attr_dict_uid =
      ((GetNotificationAttributesMsg *)s_message_size_attr_dict)->notification_uid;
  const uint32_t invalid_dict_uid =
      ((GetNotificationAttributesMsg *)s_invalid_attribute_length)->notification_uid;
  const uint32_t attribute_at_end_uid =
      ((GetNotificationAttributesMsg *)memory_with_attribute_id_at_end.attribute_data)
          ->notification_uid;
  const uint32_t loading_uid =
      ((GetNotificationAttributesMsg *)s_loading_response)->notification_uid;
  const uint32_t no_content_uid =
      ((GetNotificationAttributesMsg *)s_this_message_has_no_content_response)->notification_uid;
  const uint32_t multiple_complete_dict_uid =
      ((GetNotificationAttributesMsg *)s_multiple_complete_dicts)->notification_uid;
  const uint32_t split_timestamp_uid =
      ((GetNotificationAttributesMsg *)s_split_timestamp_dict_part_one)->notification_uid;
  const uint32_t message_dict_uid =
      ((GetNotificationAttributesMsg *)s_message_dict)->notification_uid;
  const uint32_t app_name_title_dict_uid =
      ((GetNotificationAttributesMsg *)s_app_name_title_dict)->notification_uid;
  const uint32_t unknown_app_message_dict_uid =
      ((GetNotificationAttributesMsg *)s_unknown_app_dict)->notification_uid;
  const uint32_t unknown_app_unique_title_dict_uid =
      ((GetNotificationAttributesMsg *)s_unknown_app_unique_title_dict)->notification_uid;
  const uint32_t mms_no_caption_dict_uid =
      ((GetNotificationAttributesMsg *)s_mms_no_caption_dict)->notification_uid;
  const uint32_t mms_with_caption_dict_uid =
      ((GetNotificationAttributesMsg *)s_mms_with_caption_dict)->notification_uid;

  if (buffer[0] == CommandIDGetAppAttributes) {
    s_num_requested_app_attributes++;

    fake_gattc_service_written(ChrControlPoint, 0);
    if (strcmp((const char *)&buffer[1], "com.tests.NotAnApp") == 0) {
      prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_fake_app_info_dict),
                                         (uint8_t *)s_fake_app_info_dict);
    } else {
      prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_message_app_info_dict),
                                         (uint8_t *)s_message_app_info_dict);
    }
    return 0;
  }

  // else: notif request
  uint32_t uid = ((GetNotificationAttributesMsg *)buffer)->notification_uid;
  s_num_requested_notif_attributes++;

  // The alive check, which asks for no attribute, is answered by the tests.
  if (buffer[0] == CommandIDGetNotificationAttributes && uid != s_invalid_param_uid &&
      length > sizeof(GetNotificationAttributesMsg)) {
    fake_gattc_service_written(ChrControlPoint, 0);
  }

  if (uid == complete_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_complete_dict), (uint8_t *)s_complete_dict);
    s_num_ds_notifications_received++;
  } else if (uid == chunked_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_chunked_dict_part_one),
                                       (uint8_t *)s_chunked_dict_part_one);
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_chunked_dict_part_two),
                                       (uint8_t *)s_chunked_dict_part_two);
    s_num_ds_notifications_received += 2;
  } else if (uid == message_size_attr_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_message_size_attr_dict),
                                       (uint8_t *)s_message_size_attr_dict);
    s_num_ds_notifications_received++;
  } else if (uid == attribute_at_end_uid) {
    prv_fake_receiving_ds_notification(
        PBL_ARRAY_SIZE(memory_with_attribute_id_at_end.attribute_data),
        (uint8_t *)memory_with_attribute_id_at_end.attribute_data);
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(memory_with_attribute_id_at_end_p2),
                                       (uint8_t *)memory_with_attribute_id_at_end_p2);
    s_num_ds_notifications_received += 2;
  } else if (uid == invalid_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_invalid_attribute_length),
                                       (uint8_t *)s_invalid_attribute_length);
    s_num_ds_notifications_received++;
  } else if (uid == loading_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_loading_response),
                                       (uint8_t *)s_loading_response);
    s_num_ds_notifications_received++;
  } else if (uid == no_content_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_this_message_has_no_content_response),
                                       (uint8_t *)s_this_message_has_no_content_response);
    s_num_ds_notifications_received++;
  } else if (uid == s_invalid_param_uid) {
    fake_gattc_service_written(ChrControlPoint, 0xA2);
    s_num_ds_notifications_received++;
  } else if (uid == multiple_complete_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_multiple_complete_dicts),
                                       (uint8_t *)s_multiple_complete_dicts);
    s_num_ds_notifications_received += 3;
  } else if (uid == split_timestamp_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_split_timestamp_dict_part_one),
                                       (uint8_t *)s_split_timestamp_dict_part_one);
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_split_timestamp_dict_part_two),
                                       (uint8_t *)s_split_timestamp_dict_part_two);
    s_num_ds_notifications_received += 2;
  } else if (uid == message_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_message_dict), (uint8_t *)s_message_dict);
    s_num_ds_notifications_received++;
  } else if (uid == app_name_title_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_app_name_title_dict),
                                       (uint8_t *)s_app_name_title_dict);
    s_num_ds_notifications_received++;
  } else if (uid == unknown_app_message_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_unknown_app_dict),
                                       (uint8_t *)s_unknown_app_dict);
    s_num_ds_notifications_received++;
  } else if (uid == unknown_app_unique_title_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_unknown_app_unique_title_dict),
                                       (uint8_t *)s_unknown_app_unique_title_dict);
    s_num_ds_notifications_received++;
  } else if (uid == mms_no_caption_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_mms_no_caption_dict),
                                       (uint8_t *)s_mms_no_caption_dict);
    s_num_ds_notifications_received++;
  } else if (uid == mms_with_caption_dict_uid) {
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_mms_with_caption_dict),
                                       (uint8_t *)s_mms_with_caption_dict);
    s_num_ds_notifications_received++;
  } else if (uid == s_get_wrong_data_uid) {
    // We wanted a notification attributes message, but got a app attributes message...
    prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_message_app_info_dict),
                                       (uint8_t *)s_message_app_info_dict);
    s_num_ds_notifications_received++;
  }

  return 0;
}

// Tests
///////////////////////////////////////////////////////////

#define TEST_START FILESYSTEM_FILE_TEST_SPACE_BEGIN
#define TEST_SIZE  (FILESYSTEM_FILE_TEST_SPACE_END - FILESYSTEM_FILE_TEST_SPACE_BEGIN)

PBL_TEST_SETUP(ancs) {
  s_hold_main_calls = false;
  s_held_main_call = nullptr;
  s_block_event_callback = false;
  s_num_requested_notif_attributes = 0;
  s_num_requested_app_attributes = 0;
  s_num_ds_notifications_received = 0;
  s_gatt_client_op_write_should_fail_once = false;
  s_gatt_client_op_write_should_fail_unlimited = false;
  fake_kernel_services_notifications_reset();
  fake_notification_storage_reset();
  s_num_ancs_disconnected = 0;
  fake_gattc_service_init();
  fake_gattc_service_set_write_handler(prv_handle_write);
  fake_rtc_init(0, 0);

  ancs_create(1);
  fake_gattc_service_discovered(0);
}

PBL_TEST_TEARDOWN(ancs) {
  ancs_destroy();
  pbl_test_assert_eq(prv_wallclock_work_count(1), 0);
  pbl_test_assert_eq(prv_wallclock_work_count(60), 0);
  fake_wallclock_work_cleanup();
}

// A "fake ANCS": some phones advertise a GATT service matching the ANCS UUIDs
// whose characteristics can't be subscribed to (e.g. missing CCCD). Subscribing
// fails; we must reject the service instead of asserting (which crash-loops the
// watch into recovery).
PBL_TEST(ancs, should_fail_soft_on_subscribe_failure) {
  fake_gattc_service_set_subscribe_rc(-ENOTCONN);
  fake_gattc_service_discovered(0);

  // ANCS is left disconnected rather than crashing:
  pbl_test_assert(s_num_ancs_disconnected > 0);
}

// Janky black box smoke-test to exercise the ANCS message re-assembly state
// machine
PBL_TEST(ancs, should_handle_small_and_large_messages) {
  // Get 4 complete notifications
  prv_send_notification((uint8_t *)&s_complete_dict);
  prv_send_notification((uint8_t *)&s_complete_dict);
  prv_send_notification((uint8_t *)&s_complete_dict);
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 4);
  pbl_test_assert_eq(s_num_ds_notifications_received, 4);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 4);

  // Get 4 2-part notifications
  prv_send_notification((uint8_t *)&s_chunked_dict_part_one);
  prv_send_notification((uint8_t *)&s_chunked_dict_part_one);
  prv_send_notification((uint8_t *)&s_chunked_dict_part_one);
  prv_send_notification((uint8_t *)&s_chunked_dict_part_one);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 4 + 4);
  pbl_test_assert_eq(s_num_ds_notifications_received, 4 + 2 * 4);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 4 + 4);

  // Some alternating complete / 2-part notifications
  prv_send_notification((uint8_t *)&s_complete_dict);
  prv_send_notification((uint8_t *)&s_chunked_dict_part_one);
  prv_send_notification((uint8_t *)&s_complete_dict);
  prv_send_notification((uint8_t *)&s_chunked_dict_part_one);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 8 + 4);
  pbl_test_assert_eq(s_num_ds_notifications_received, 12 + 1 + 2 + 1 + 2);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 4 + 4 + 4);

  // Send a "corrupted" notification.
  prv_send_notification((uint8_t *)&s_invalid_attribute_length);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 12 + 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 18 + 1);
  // No increment:
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 4 + 4 + 4);
}

PBL_TEST(ancs, should_handle_message_size_attribute) {
  prv_send_notification((uint8_t *)&s_message_size_attr_dict);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

PBL_TEST(ancs, should_filter_out_loading_messages_from_mail_app) {
  // Get notification for which we'll get a "Loading..." response:
  prv_send_notification((uint8_t *)&s_loading_response);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 1);
  // Assert it got filtered out:
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // Get notification for which we'll get a "This message has no content." response:
  prv_send_notification((uint8_t *)&s_this_message_has_no_content_response);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 2);
  pbl_test_assert_eq(s_num_ds_notifications_received, 2);
  // Assert it got filtered out:
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

PBL_TEST(ancs, should_filter_out_duplicate_messages) {
  // With an empty db, new notifications should be added as usual
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);
  pbl_test_assert_eq(fake_notification_storage_get_remove_count(), 0);

  // We should reject any notification that matches and has the exact same uid
  uint32_t uid = ((GetNotificationAttributesMsg *)&s_complete_dict)->notification_uid;
  fake_notification_storage_set_existing_ancs_notification(&(Uuid)UUID_SYSTEM, uid);
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);
  pbl_test_assert_eq(fake_notification_storage_get_remove_count(), 0);

  // If there's a notification that matches with a different uid, we update the notification by
  // removing and then storing again (we don't send a NotificationAdded event)
  fake_notification_storage_set_existing_ancs_notification(&(Uuid)UUID_SYSTEM, UINT32_MAX);
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 2);
  pbl_test_assert_eq(fake_notification_storage_get_remove_count(), 1);
}

PBL_TEST(ancs, should_handle_split_timestamp_messages) {
  prv_send_notification((uint8_t *)&s_split_timestamp_dict_part_one);

  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 2);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

PBL_TEST(ancs, attribute_at_end) {
  prv_send_notification((uint8_t *)&memory_with_attribute_id_at_end.attribute_data);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 2);
}

PBL_TEST(ancs, app_name_cache) {
  prv_send_notification((uint8_t *)&s_message_dict);
  prv_send_notification((uint8_t *)&s_message_dict);

  pbl_test_assert_eq(s_num_requested_notif_attributes, 2);
  // should have gotten cached the second time around
  pbl_test_assert_eq(s_num_requested_app_attributes, 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 2);
}

PBL_TEST(ancs, ancs_invalid_param) {
  NSNotification ns_notification = {
    .event_id = PBL_BT_ANCS_EVENT_ADDED,
    .event_flags = 0,
    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
    .category_count = 1,
    .uid = 0,
  };

  const uint32_t complete_dict_uid =
      ((GetNotificationAttributesMsg *)s_complete_dict)->notification_uid;

  ns_notification.uid = s_invalid_param_uid;
  // This will return with an error ANCS_INVALID_PARAM
  // Should not get re-requested
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  pbl_test_assert_eq(s_num_ds_notifications_received, 1);

  ns_notification.uid = complete_dict_uid;
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 2);
  pbl_test_assert_eq(s_num_ds_notifications_received, 2);

  ns_notification.uid = s_invalid_param_uid;
  // This will return with an error ANCS_INVALID_PARAM
  // Should not get re-requested
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 3);
  pbl_test_assert_eq(s_num_ds_notifications_received, 3);

  ns_notification.uid = s_invalid_param_uid;
  // This will return with an error ANCS_INVALID_PARAM
  // Should not get re-requested
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 4);
  pbl_test_assert_eq(s_num_ds_notifications_received, 4);

  ns_notification.uid = complete_dict_uid;
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 5);
  pbl_test_assert_eq(s_num_ds_notifications_received, 5);
}

extern ANCSClientState prv_get_state(void);
extern void prv_check_ancs_alive(void);
extern uint32_t prv_get_queue_depth(void);
extern bool prv_queue_contains_uid(uint32_t uid);
extern void prv_is_ancs_alive_launcher_task_cb(void *data);

// Send a notification whose uid the fake never answers, so the head wedges.
static void prv_send_unanswered_notification(uint32_t uid) {
  NSNotification ns_notification = {
    .event_id = PBL_BT_ANCS_EVENT_ADDED,
    .event_flags = 0,
    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
    .category_count = 1,
    .uid = uid,
  };
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
}

PBL_TEST(ancs, alive_check_disconnection) {
  prv_check_ancs_alive();
  // check we're in the alive check state and we sent a single request
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateAliveCheck);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  // simulate a disconnection/reconnection
  ancs_handle_services_changed();
  fake_gattc_service_discovered(0);
  // we should be back in the Idle state
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateIdle);
  // Make sure we can still receive notifications
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 2);
  pbl_test_assert_eq(s_num_ds_notifications_received, 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

// iOS answers the alive check with an ATT error when it no longer lets this
// watch read notifications. Warn the user once, and re-arm only after iOS
// answers normally again.
PBL_TEST(ancs, alive_check_rejected_warns_user_once) {
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  // Further rejections, including across a reconnect, don't repeat the warning.
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  ancs_handle_services_changed();
  fake_gattc_service_discovered(0);
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  // iOS answers normally again: a later block warns again.
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0xA2);
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0x03);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);

  prv_check_ancs_alive();
  fake_gattc_service_written(ChrControlPoint, 0xA2);
}

PBL_TEST(ancs, notification_dismissal) {
  NSNotification ns_notification = {
    .event_id = PBL_BT_ANCS_EVENT_REMOVED,
    .event_flags = 0,
    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
    .category_count = 1,
  };

  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), 1);
}

// Clearing the phone's notifications removes them all at once. They take a single call on Main,
// which handles one per run.
PBL_TEST(ancs, removal_burst) {
  const uint32_t num_removed = 100;
  NSNotification ns_notification = {
    .event_id = PBL_BT_ANCS_EVENT_REMOVED,
    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
    .category_count = 1,
  };

  s_hold_main_calls = true;
  for (uint32_t i = 0; i < num_removed; i++) {
    prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  }
  pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), 0);

  uint32_t num_runs = 0;
  while (s_held_main_call != nullptr) {
    void (*callback)(void *data) = s_held_main_call;
    s_held_main_call = nullptr;
    callback(nullptr);
    pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), ++num_runs);
  }
  pbl_test_assert_eq(num_runs, num_removed);
}

PBL_TEST(ancs, notification_parsing) {
  // Test a recognized app with a duplicated title
  // Run multiple times to make sure we're not corrupting the app name cache
  for (int i = 0; i < 4; ++i) {
    prv_send_notification((uint8_t *)&s_app_name_title_dict);
    prv_cmp_last_received_notification(&s_app_name_title_parsed_item);
  }

  // Test an unrecognized app with a duplicated title
  prv_send_notification((uint8_t *)&s_unknown_app_dict);
  prv_cmp_last_received_notification(&s_unknown_app_parsed_item);

  // Make sure both apps attributes were requested (Messages and FakeApp)
  pbl_test_assert_eq(s_num_requested_app_attributes, 2);

  // Test a recognized app with a unique title
  prv_send_notification((uint8_t *)&s_message_dict);
  prv_cmp_last_received_notification(&s_message_parsed_item);

  // Test an unrecognized app with a unique title
  prv_send_notification((uint8_t *)&s_unknown_app_unique_title_dict);
  prv_cmp_last_received_notification(&s_unknown_app_unique_title_parsed_item);

  // Test an MMS without a caption
  prv_send_notification_with_event_flags((uint8_t *)&s_mms_no_caption_dict, EventFlagMultiMedia);
  prv_cmp_last_received_notification(&s_mms_no_caption_parsed_item);

  // Test an MMS with a caption
  prv_send_notification_with_event_flags((uint8_t *)&s_mms_with_caption_dict, EventFlagMultiMedia);
  prv_cmp_last_received_notification(&s_mms_with_caption_parsed_item);

  // Test a third party notification with the MultiMedia EventFlag
  prv_send_notification_with_event_flags((uint8_t *)&s_unknown_app_unique_title_dict,
                                         EventFlagMultiMedia);
  prv_cmp_last_received_notification(&s_unknown_app_unique_title_parsed_item);
}

// EventFlagSilent must be propagated and end up as
// header.silent on the stored notification
PBL_TEST(ancs, silent_event_flag) {
  // Without the Silent flag the stored notification must not be marked silent
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  TimelineItem *notification = fake_notification_storage_get_last_notification();
  pbl_test_assert_eq(notification->header.silent, 0);

  // With the Silent flag the stored notification must be marked silent
  prv_send_notification_with_event_flags((uint8_t *)&s_complete_dict, EventFlagSilent);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);
  notification = fake_notification_storage_get_last_notification();
  pbl_test_assert_eq(notification->header.silent, 1);
  pbl_test_assert_eq(notification->header.ancs_notif, 1);
}

// Make sure we send an ANCS_DISCONNECTED event whenever our session goes away
PBL_TEST(ancs, disconnection) {
  // Simulate a disconnection/reconnection
  ancs_handle_services_changed();
  fake_gattc_service_discovered(0);
  pbl_test_assert(s_num_ancs_disconnected > 0);
  s_num_ancs_disconnected = 0;

  // The service is gone
  ancs_handle_services_changed();
  fake_gattc_service_discovered(-ENOENT);
  pbl_test_assert(s_num_ancs_disconnected > 0);
  s_num_ancs_disconnected = 0;

  // Make sure that losing BT altogether sends the event
  ancs_destroy();
  pbl_test_assert(s_num_ancs_disconnected > 0);
  s_num_ancs_disconnected = 0;
}

PBL_TEST(ancs, unrequested_notifications) {
  prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_complete_dict), (uint8_t *)s_complete_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  prv_fake_receiving_ds_notification(PBL_ARRAY_SIZE(s_message_app_info_dict),
                                     (uint8_t *)s_message_app_info_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

PBL_TEST(ancs, handle_unexpected_notifications) {
  NSNotification ns_notification = {
    .event_id = PBL_BT_ANCS_EVENT_ADDED,
    .event_flags = 0,
    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
    .category_count = 1,
    .uid = s_get_wrong_data_uid,
  };
  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t *)&ns_notification);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  // And make sure we get to a state where we can handle more messages
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 2);
  pbl_test_assert_eq(s_num_ds_notifications_received, 2);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

PBL_TEST(ancs, get_notif_attributes_retry) {
  s_gatt_client_op_write_should_fail_once = true;

  prv_send_notification((uint8_t *)&s_complete_dict);
  // We will be successful on the retry (second attempt)
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  s_gatt_client_op_write_should_fail_unlimited = true;
  prv_send_notification((uint8_t *)&s_complete_dict);
  // The retry fails and we give up on this one
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);

  // And make sure we get to a state where we can handle more messages
  s_gatt_client_op_write_should_fail_unlimited = false;
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);
}

PBL_TEST(ancs, reset_after_retry) {
  s_block_event_callback = true;
  s_gatt_client_op_write_should_fail_once = true;
  prv_send_notification((uint8_t *)&s_complete_dict);
  ancs_handle_services_changed();
  fake_gattc_service_discovered(-ENOENT);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateIdle);
}

// Services of the phone that change leave the session alone if ANCS is still where it was: the
// client then reports nothing.
PBL_TEST(ancs, services_changed_elsewhere) {
  prv_send_unanswered_notification(0xD0000001);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);
  s_num_ancs_disconnected = 0;

  ancs_handle_services_changed();

  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);
  pbl_test_assert_eq(s_num_ancs_disconnected, 0);
}

// A lost DS response must not wedge the queue: the watchdog drops the stuck head.
PBL_TEST(ancs, op_timeout_recovers_wedged_head) {
  // The fake never answers this uid, so the head wedges in-flight.
  prv_send_unanswered_notification(0xD0000001);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);

  // Queue more behind it (distinct uids so they aren't deduped).
  prv_send_notification((uint8_t *)&s_complete_dict);
  prv_send_notification((uint8_t *)&s_message_size_attr_dict);
  pbl_test_assert_eq(prv_get_queue_depth(), 3);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);

  fake_wallclock_work_advance(1, ANCS_OP_RESPONSE_TIMEOUT_SECONDS - 1);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);

  // Watchdog fires: stuck head dropped, queue drains.
  fake_wallclock_work_advance(1, 1);

  pbl_test_assert_eq(prv_get_state(), ANCSClientStateIdle);
  pbl_test_assert_eq(prv_get_queue_depth(), 0);
  pbl_test_assert_eq(s_num_requested_notif_attributes, 3);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 2);
  pbl_test_assert_eq(prv_wallclock_work_count(1), 0);
}

// When full, evict the oldest pending request rather than drop the newest.
PBL_TEST(ancs, queue_full_evicts_oldest) {
  // Wedge the head so nothing drains while we fill the queue.
  prv_send_unanswered_notification(0xD0000002);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);

  // Fill the queue (1 head + 15 pending == ANCS_NOTIF_QUEUE_MAX_DEPTH).
  const uint32_t first_pending = 0xC0000000;
  for (uint32_t i = 0; i < 15; i++) {
    prv_send_unanswered_notification(first_pending + i);
  }
  pbl_test_assert_eq(prv_get_queue_depth(), 16);
  pbl_test_assert(prv_queue_contains_uid(first_pending));

  // One more while full: oldest evicted, newest kept, head safe.
  const uint32_t newest = 0xB0000000;
  prv_send_unanswered_notification(newest);

  pbl_test_assert_eq(prv_get_queue_depth(), 16);
  pbl_test_assert(prv_queue_contains_uid(newest));
  pbl_test_assert(!prv_queue_contains_uid(first_pending));
  pbl_test_assert(prv_queue_contains_uid(0xD0000002));
}

// If wedged across consecutive alive checks, escalate to flush + resubscribe.
PBL_TEST(ancs, alive_check_escalates_when_wedged) {
  prv_send_unanswered_notification(0xD0000003);
  prv_send_notification((uint8_t *)&s_complete_dict);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);
  pbl_test_assert_eq(prv_get_queue_depth(), 2);

  // First busy alive check: defer, don't escalate yet.
  prv_is_ancs_alive_launcher_task_cb(nullptr);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateRequestedNotification);
  pbl_test_assert_eq(prv_get_queue_depth(), 2);

  // Second consecutive busy alive check: force flush + resubscribe.
  prv_is_ancs_alive_launcher_task_cb(nullptr);
  pbl_test_assert_eq(prv_get_state(), ANCSClientStateIdle);
  pbl_test_assert_eq(prv_get_queue_depth(), 0);
}

// s_complete_dict is dated 2013-11-05T18:19:28
#define COMPLETE_DICT_TIME 1383675568

static void prv_subscribe_data_source(void) {
  fake_gattc_service_subscribed(ChrDataSource, true, 0);
}

// Establish a session, lose it at lost_time and reconnect at now.
static void prv_reconnect(time_t lost_time, time_t now) {
  prv_subscribe_data_source();
  pbl_realtime_set(lost_time);
  ancs_handle_services_changed();
  fake_gattc_service_discovered(-ENOENT);
  pbl_realtime_set(now);
  ancs_handle_services_changed();
  fake_gattc_service_discovered(0);
  prv_subscribe_data_source();
}

static void prv_send_pre_existing_complete_dict(void) {
  prv_send_notification_with_event_flags((uint8_t *)&s_complete_dict, EventFlagPreExisting);
}

// Posted while disconnected and still fresh: alert as if it just arrived.
PBL_TEST(ancs, recovered_recent_notification_alerts) {
  prv_reconnect(COMPLETE_DICT_TIME - 120, COMPLETE_DICT_TIME + 60);
  prv_send_pre_existing_complete_dict();

  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
}

// Posted while disconnected but a while ago: keep it, but don't alert.
PBL_TEST(ancs, recovered_old_notification_stored_silently) {
  prv_reconnect(COMPLETE_DICT_TIME - 120, COMPLETE_DICT_TIME + 30 * 60);
  prv_send_pre_existing_complete_dict();

  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

// Posted before the session was lost: already seen, ignore it.
PBL_TEST(ancs, pre_existing_from_before_disconnection_ignored) {
  prv_reconnect(COMPLETE_DICT_TIME + 10 * 60, COMPLETE_DICT_TIME + 20 * 60);
  prv_send_pre_existing_complete_dict();

  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 0);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
}

// The window is 10 s from the subscribe; after it, pre-existing ones are new.
PBL_TEST(ancs, pre_existing_window_ends_after_10_s) {
  prv_reconnect(COMPLETE_DICT_TIME + 10 * 60, COMPLETE_DICT_TIME + 20 * 60);
  prv_send_pre_existing_complete_dict();
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 0);

  fake_rtc_increment_ticks(10 * PBL_TICK_HZ);
  prv_send_pre_existing_complete_dict();
  pbl_test_assert_eq(fake_notification_storage_get_store_count(), 1);
}

// No Longer Supported
// void test_ancs__should_handle_response_with_multiple_notifications(void) {
//
//  NSNotification ns_notification = {
//    .event_id = PBL_BT_ANCS_EVENT_ADDED,
//    .event_flags = 0,
//    .category_id = PBL_BT_ANCS_CATEGORY_SOCIAL,
//    .category_count = 1,
//    .uid = 0,
//  };
//
//  const uint32_t multiple_complete_dict_uid =
//  ((GetNotificationAttributesMsg*)s_multiple_complete_dicts)->notification_uid;
//  ns_notification.uid = multiple_complete_dict_uid;
//  prv_fake_receiving_ns_notification(sizeof(ns_notification), (uint8_t*) &ns_notification);
//  pbl_test_assert_eq(s_num_requested_notif_attributes, 1);
//  pbl_test_assert_eq(s_num_ds_notifications_received, 3);
//
//  // The last one was a phone notification but I changed it so it no longer is
//  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 3);
//}
