/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/util/size.h>

#include <applib/applib_malloc.auto.h>
#include <clar.h>
#include <pebble/services/notifications/notification_conversation.h>
#include <pebble/services/notifications/notification_storage.h>

// Stubs
////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>

extern void notification_storage_reset(void);

bool alerts_preferences_get_notification_dismissal_sync(void) {
  return false;
}

typedef void (*pbl_work_call_fn_t)(void *data);

bool pbl_sys_work_call(pbl_work_call_fn_t cb, void *data) {
  return true;
}

PebblePhoneCaller *phone_call_util_create_caller(const char *number, const char *name) {
  return nullptr;
}

// Helpers
////////////////////////////////////

static const time_t NOW = 1000000;

typedef struct {
  Attribute attributes[5];
  TimelineItem item;
} TestItem;

//! An Android message, or an iOS one when app is set
static TimelineItem *prv_item(TestItem *t, uint8_t n, time_t timestamp, const char *sender,
                              const char *title, const char *body, const char *app) {
  int count = 0;
  if (sender) {
    t->attributes[count++] = (Attribute){.id = AttributeIdSender, .cstring = (char *)sender};
  }
  t->attributes[count++] = (Attribute){.id = AttributeIdTitle, .cstring = (char *)title};
  t->attributes[count++] = (Attribute){.id = AttributeIdBody, .cstring = (char *)body};
  if (app) {
    t->attributes[count++] = (Attribute){.id = AttributeIdiOSAppIdentifier, .cstring = (char *)app};
  }
  t->item = (TimelineItem){
    .header =
        {
          .id = UuidMake(n, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
          .timestamp = timestamp,
          .type = TimelineItemTypeNotification,
          .layout = LayoutIdNotification,
          .ancs_notif = (app != nullptr),
        },
    .attr_list = {.num_attributes = count, .attributes = t->attributes},
  };
  return &t->item;
}

static void prv_store(uint8_t n, time_t timestamp, const char *sender, const char *title,
                      const char *body) {
  TestItem t;
  notification_storage_store(prv_item(&t, n, timestamp, sender, title, body, nullptr));
}

// Setup
////////////////////////////////////

void test_notification_conversation__initialize(void) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  notification_storage_reset();
}

void test_notification_conversation__cleanup(void) {
}

// Tests
////////////////////////////////////

void test_notification_conversation__key(void) {
  TestItem t;
  char buf[160];
  const char *sender;

  // Android one-to-one: the Sender
  const char *key = notification_conversation_key(
      prv_item(&t, 1, NOW, "Brad", "Brad", "hi", nullptr), buf, sizeof(buf), &sender);
  cl_assert_equal_s(key, "Brad");
  cl_assert(sender == nullptr);

  // Android group: the conversation, and the person from its title
  key = notification_conversation_key(prv_item(&t, 1, NOW, "Family", "Family: Mom", "hi", nullptr),
                                      buf, sizeof(buf), &sender);
  cl_assert_equal_s(key, "Family");
  cl_assert_equal_s(sender, "Mom");

  // iOS: the app and the person
  key = notification_conversation_key(
      prv_item(&t, 1, NOW, "Ana", "Ana", "hi", "com.apple.MobileSMS"), buf, sizeof(buf), &sender);
  cl_assert_equal_s(key, "com.apple.MobileSMS|p|Ana");

  // iOS calls aren't messages
  cl_assert(notification_conversation_key(
                prv_item(&t, 1, NOW, "Ana", "Ana", "Missed call", "com.apple.mobilephone"), buf,
                sizeof(buf), &sender) == nullptr);

  // Not a message
  cl_assert(notification_conversation_key(prv_item(&t, 1, NOW, nullptr, "Uber", "ride", nullptr),
                                          buf, sizeof(buf), &sender) == nullptr);
}

void test_notification_conversation__add_keeps_newest_in_order(void) {
  NotificationConversation conversation = {};
  const Uuid id = UUID_INVALID;
  const time_t times[] = {50, 10, 40, 20, 30, 60};
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(times); i++) {
    notification_conversation_add(&conversation, &id, times[i], nullptr, "m");
  }
  cl_assert_equal_i(conversation.num_earlier, NOTIFICATION_CONVERSATION_MAX_EARLIER);
  cl_assert_equal_i(conversation.earlier[0].timestamp, 30);
  cl_assert_equal_i(conversation.earlier[1].timestamp, 40);
  cl_assert_equal_i(conversation.earlier[2].timestamp, 50);
  cl_assert_equal_i(conversation.earlier[3].timestamp, 60);
}

void test_notification_conversation__gathers_recent_messages_of_the_conversation(void) {
  prv_store(1, NOW - 11 * 60, "Brad", "Brad", "too old");
  prv_store(2, NOW - 9 * 60, "Brad", "Brad", "first");
  prv_store(3, NOW - 60, "Ana", "Ana", "someone else");
  prv_store(4, NOW - 30, "Brad", "Brad", "second");
  prv_store(5, NOW + 30, "Brad", "Brad", "after the newest");
  prv_store(6, NOW - 20, nullptr, "Brad", "not a message");

  TestItem t;
  NotificationConversation *conversation =
      notification_conversation_create(prv_item(&t, 9, NOW, "Brad", "Brad", "newest", nullptr));
  cl_assert(conversation);
  cl_assert_equal_i(conversation->num_earlier, 2);
  cl_assert_equal_s(conversation->earlier[0].body, "first");
  cl_assert_equal_s(conversation->earlier[1].body, "second");
  cl_assert_equal_s(conversation->name, "Brad");
  cl_assert_equal_s(conversation->newest_sender, "");
  applib_free(conversation);
}

void test_notification_conversation__group_senders(void) {
  prv_store(1, NOW - 60, "Family", "Family: Mom", "Dinner at 7");
  prv_store(2, NOW - 30, "Family", "Family: Dad", "Wine");

  TestItem t;
  NotificationConversation *conversation = notification_conversation_create(
      prv_item(&t, 9, NOW, "Family", "Family: Sam", "Can I bring Alex?", nullptr));
  cl_assert(conversation);
  cl_assert_equal_i(conversation->num_earlier, 2);
  cl_assert_equal_s(conversation->earlier[0].sender, "Mom");
  cl_assert_equal_s(conversation->earlier[1].sender, "Dad");
  cl_assert_equal_s(conversation->name, "Family");
  cl_assert_equal_s(conversation->newest_sender, "Sam");
  applib_free(conversation);
}

void test_notification_conversation__none_without_earlier_messages(void) {
  prv_store(1, NOW - 60, "Ana", "Ana", "someone else");
  TestItem t;
  cl_assert(notification_conversation_create(
                prv_item(&t, 9, NOW, "Brad", "Brad", "newest", nullptr)) == nullptr);
}

void test_notification_conversation__ios_group_and_person_of_the_same_name_differ(void) {
  TestItem t;
  char dm[160];
  char group[160];
  const char *sender;
  notification_conversation_key(prv_item(&t, 1, NOW, "Alex", "Alex", "hi", "com.apple.MobileSMS"),
                                dm, sizeof(dm), &sender);
  TimelineItem *item = prv_item(&t, 2, NOW, "Sam", "Sam", "hi", "com.apple.MobileSMS");
  t.attributes[item->attr_list.num_attributes++] =
      (Attribute){.id = AttributeIdSubtitle, .cstring = "Alex"};
  notification_conversation_key(item, group, sizeof(group), &sender);
  cl_assert_equal_s(sender, "Sam");
  cl_assert(strcmp(dm, group) != 0);
}

void test_notification_conversation__same_second_only_takes_earlier_arrivals(void) {
  prv_store(1, NOW, "Brad", "Brad", "before");
  prv_store(9, NOW, "Brad", "Brad", "newest");
  prv_store(3, NOW, "Brad", "Brad", "after");

  TestItem t;
  NotificationConversation *conversation =
      notification_conversation_create(prv_item(&t, 9, NOW, "Brad", "Brad", "newest", nullptr));
  cl_assert(conversation);
  cl_assert_equal_i(conversation->num_earlier, 1);
  cl_assert_equal_s(conversation->earlier[0].body, "before");
  applib_free(conversation);
}
