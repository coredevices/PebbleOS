/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/applib_malloc.h>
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

PBL_TEST_SETUP(notification_conversation) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  notification_storage_reset();
}

PBL_TEST_TEARDOWN(notification_conversation) {
}

// Tests
////////////////////////////////////

PBL_TEST(notification_conversation, key) {
  TestItem t;
  char buf[160];
  const char *sender;

  // Android one-to-one: the Sender
  const char *key = notification_conversation_key(
      prv_item(&t, 1, NOW, "Brad", "Brad", "hi", nullptr), buf, sizeof(buf), &sender);
  pbl_test_assert_str_eq(key, "Brad");
  pbl_test_assert(sender == nullptr);

  // Android group: the conversation, and the person from its title
  key = notification_conversation_key(prv_item(&t, 1, NOW, "Family", "Family: Mom", "hi", nullptr),
                                      buf, sizeof(buf), &sender);
  pbl_test_assert_str_eq(key, "Family");
  pbl_test_assert_str_eq(sender, "Mom");

  key = notification_conversation_key(
      prv_item(&t, 1, NOW, "Family", "Family (3 messages): Mom", "hi", nullptr), buf, sizeof(buf),
      &sender);
  pbl_test_assert_str_eq(key, "Family");
  pbl_test_assert_str_eq(sender, "Mom");

  // iOS: the app and the person
  key = notification_conversation_key(
      prv_item(&t, 1, NOW, "Ana", "Ana", "hi", "com.apple.MobileSMS"), buf, sizeof(buf), &sender);
  pbl_test_assert_str_eq(key, "com.apple.MobileSMS|p|Ana");

  // iOS calls aren't messages
  pbl_test_assert(notification_conversation_key(
                      prv_item(&t, 1, NOW, "Ana", "Ana", "Missed call", "com.apple.mobilephone"),
                      buf, sizeof(buf), &sender) == nullptr);

  // Not a message
  pbl_test_assert(
      notification_conversation_key(prv_item(&t, 1, NOW, nullptr, "Uber", "ride", nullptr), buf,
                                    sizeof(buf), &sender) == nullptr);

  // Android Sender whitespace is trimmed, and only whitespace isn't a conversation
  key = notification_conversation_key(
      prv_item(&t, 1, NOW, " Family ", "Family: Mom", "hi", nullptr), buf, sizeof(buf), &sender);
  pbl_test_assert_str_eq(key, "Family");
  pbl_test_assert_str_eq(sender, "Mom");
  pbl_test_assert(notification_conversation_key(prv_item(&t, 1, NOW, "  ", "x", "hi", nullptr), buf,
                                                sizeof(buf), &sender) == nullptr);
}

PBL_TEST(notification_conversation, name) {
  TestItem t;
  pbl_test_assert_str_eq(notification_conversation_name(
                             prv_item(&t, 1, NOW, "Ana", "Ana", "hi", "com.apple.MobileSMS")),
                         "Ana");
  // An iOS MMS has only a Sender
  t.attributes[0] = (Attribute){.id = AttributeIdSender, .cstring = "Ana"};
  t.item.attr_list.num_attributes = 1;
  pbl_test_assert_str_eq(notification_conversation_name(&t.item), "Ana");
}

PBL_TEST(notification_conversation, add_keeps_newest_in_order) {
  NotificationConversation conversation = {};
  const Uuid id = UUID_INVALID;
  const time_t times[] = {50, 10, 40, 20, 30, 60};
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(times); i++) {
    notification_conversation_add(&conversation, &id, times[i], nullptr, "m");
  }
  pbl_test_assert_eq(conversation.num_earlier, NOTIFICATION_CONVERSATION_MAX_EARLIER);
  pbl_test_assert_eq(conversation.earlier[0].timestamp, 30);
  pbl_test_assert_eq(conversation.earlier[1].timestamp, 40);
  pbl_test_assert_eq(conversation.earlier[2].timestamp, 50);
  pbl_test_assert_eq(conversation.earlier[3].timestamp, 60);
}

PBL_TEST(notification_conversation, gathers_recent_messages_of_the_conversation) {
  prv_store(1, NOW - 11 * 60, "Brad", "Brad", "too old");
  prv_store(2, NOW - 9 * 60, "Brad", "Brad", "first");
  prv_store(3, NOW - 60, "Ana", "Ana", "someone else");
  prv_store(4, NOW - 30, "Brad", "Brad", "second");
  prv_store(5, NOW + 30, "Brad", "Brad", "after the newest");
  prv_store(6, NOW - 20, nullptr, "Brad", "not a message");

  TestItem t;
  NotificationConversation *conversation =
      notification_conversation_create(prv_item(&t, 9, NOW, "Brad", "Brad", "newest", nullptr));
  pbl_test_assert(conversation);
  pbl_test_assert_eq(conversation->num_earlier, 2);
  pbl_test_assert_str_eq(conversation->earlier[0].body, "first");
  pbl_test_assert_str_eq(conversation->earlier[1].body, "second");
  pbl_test_assert_str_eq(conversation->name, "Brad");
  pbl_test_assert_str_eq(conversation->newest_sender, "");
  applib_free(conversation);
}

PBL_TEST(notification_conversation, group_senders) {
  prv_store(1, NOW - 60, "Family", "Family: Mom", "Dinner at 7");
  prv_store(2, NOW - 30, "Family", "Family: Dad", "Wine");

  TestItem t;
  NotificationConversation *conversation = notification_conversation_create(
      prv_item(&t, 9, NOW, "Family", "Family: Sam", "Can I bring Alex?", nullptr));
  pbl_test_assert(conversation);
  pbl_test_assert_eq(conversation->num_earlier, 2);
  pbl_test_assert_str_eq(conversation->earlier[0].sender, "Mom");
  pbl_test_assert_str_eq(conversation->earlier[1].sender, "Dad");
  pbl_test_assert_str_eq(conversation->name, "Family");
  pbl_test_assert_str_eq(conversation->newest_sender, "Sam");
  applib_free(conversation);
}

PBL_TEST(notification_conversation, none_without_earlier_messages) {
  prv_store(1, NOW - 60, "Ana", "Ana", "someone else");
  TestItem t;
  pbl_test_assert(notification_conversation_create(
                      prv_item(&t, 9, NOW, "Brad", "Brad", "newest", nullptr)) == nullptr);
}

PBL_TEST(notification_conversation, ios_group_and_person_of_the_same_name_differ) {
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
  pbl_test_assert_str_eq(sender, "Sam");
  pbl_test_assert(strcmp(dm, group) != 0);
}

PBL_TEST(notification_conversation, same_second_only_takes_earlier_arrivals) {
  prv_store(1, NOW, "Brad", "Brad", "before");
  prv_store(9, NOW, "Brad", "Brad", "newest");
  prv_store(3, NOW, "Brad", "Brad", "after");

  TestItem t;
  NotificationConversation *conversation =
      notification_conversation_create(prv_item(&t, 9, NOW, "Brad", "Brad", "newest", nullptr));
  pbl_test_assert(conversation);
  pbl_test_assert_eq(conversation->num_earlier, 1);
  pbl_test_assert_str_eq(conversation->earlier[0].body, "before");
  applib_free(conversation);
}

PBL_TEST(notification_conversation, long_bodies_end_in_an_ellipsis) {
  NotificationConversation conversation = {};
  const Uuid id = UUID_INVALID;
  char body[NOTIFICATION_CONVERSATION_TEXT_SIZE + 20];
  const size_t keep = NOTIFICATION_CONVERSATION_TEXT_SIZE - 1;

  // Exactly what fits is kept whole
  memset(body, 'a', keep);
  body[keep] = '\0';
  notification_conversation_add(&conversation, &id, 10, nullptr, body);
  pbl_test_assert_str_eq(conversation.earlier[0].body, body);

  // Longer is cut, with an ellipsis
  memset(body, 'a', sizeof(body) - 1);
  body[sizeof(body) - 1] = '\0';
  notification_conversation_add(&conversation, &id, 20, nullptr, body);
  const char *cut = conversation.earlier[1].body;
  pbl_test_assert_eq(strlen(cut), keep);
  pbl_test_assert(strcmp(&cut[keep - 3], "\xE2\x80\xA6") == 0);

  // A multi-byte character isn't split by the cut: one ASCII byte, then é (two bytes) after it,
  // puts the cut on an é's second byte
  body[0] = 'a';
  for (size_t i = 1; i + 1 < sizeof(body); i += 2) {
    body[i] = '\xC3';
    body[i + 1] = '\xA9';
  }
  body[sizeof(body) - 1] = '\0';
  notification_conversation_add(&conversation, &id, 30, nullptr, body);
  cut = conversation.earlier[2].body;
  const size_t end = strlen(cut) - 3;
  pbl_test_assert(strcmp(&cut[end], "\xE2\x80\xA6") == 0);
  pbl_test_assert_eq(end, NOTIFICATION_CONVERSATION_TEXT_SIZE - 5);
}
