/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/pp/protocol.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/send_text_service.h>
#include <pebble/services/timeline/item.h>

FAKE_VALUE_FUNC(iOSNotifPrefs *, ios_notif_pref_db_get_prefs, const uint8_t *, int);
FAKE_VOID_FUNC(ios_notif_pref_db_free_prefs, iOSNotifPrefs *);
FAKE_VALUE_FUNC(TimelineItemAction *, timeline_item_action_group_find_reply_action,
                const TimelineItemActionGroup *);

static iOSNotifPrefs s_prefs;
static TimelineItemAction s_reply;
static struct pbl_wire_subscriber *s_subscribed;
static struct blob_db_change s_change;
static bool s_phone_support;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  s_subscribed = subscriber;
}

bool blob_db_get_change(void *data, struct blob_db_change *change) {
  pbl_test_assert_ptr_eq(data, &s_change);
  *change = s_change;
  if (change->event.key != nullptr) {
    change->event.key = change->key;
  }
  return true;
}

void app_session_get_system_capabilities(struct pbl_pp_capabilities *capabilities_out) {
  *capabilities_out = (struct pbl_pp_capabilities){0};
  capabilities_out->send_text_support = s_phone_support;
}

static void prv_set_prefs(bool stored, bool has_reply) {
  ios_notif_pref_db_get_prefs_fake.return_val = stored ? &s_prefs : nullptr;
  timeline_item_action_group_find_reply_action_fake.return_val = has_reply ? &s_reply : nullptr;
}

static void prv_blobdb_event(BlobDBId db, BlobDBEventType type, const char *key) {
  s_change = (struct blob_db_change){
    .event = {
      .db_id = db,
      .type = type,
      .key = key ? s_change.key : nullptr,
      .key_len = key ? strlen(key) : 0,
    },
  };
  if (key) {
    memcpy(s_change.key, key, strlen(key));
  }
  s_subscribed->fn(&s_change, s_subscribed->context);
}

static void prv_blobdb_changes_lost(void) {
  s_change = (struct blob_db_change){.lost = true};
  s_subscribed->fn(&s_change, s_subscribed->context);
}

PBL_TEST_SETUP(send_text_service) {
  RESET_FAKE(ios_notif_pref_db_get_prefs);
  RESET_FAKE(ios_notif_pref_db_free_prefs);
  RESET_FAKE(timeline_item_action_group_find_reply_action);
  s_subscribed = nullptr;
  s_phone_support = true;
}

PBL_TEST(send_text_service, init_with_reply_action) {
  prv_set_prefs(true, true);
  send_text_service_init();

  pbl_test_assert_eq(ios_notif_pref_db_get_prefs_fake.call_count, 1);
  pbl_test_assert_eq(ios_notif_pref_db_get_prefs_fake.arg1_val,
                     (int)strlen(SEND_TEXT_NOTIF_PREF_KEY));
  pbl_test_assert_ptr_eq(timeline_item_action_group_find_reply_action_fake.arg0_val,
                         &s_prefs.action_group);
  pbl_test_assert_eq(ios_notif_pref_db_free_prefs_fake.call_count, 1);
  pbl_test_assert_ptr_eq(ios_notif_pref_db_free_prefs_fake.arg0_val, &s_prefs);
  pbl_test_assert(s_subscribed != nullptr);
  pbl_test_assert_ptr_eq(s_subscribed->chan, &blob_db_chan);

  pbl_test_assert(send_text_service_is_send_text_supported());
  // The phone must support it too
  s_phone_support = false;
  pbl_test_assert(!send_text_service_is_send_text_supported());
}

PBL_TEST(send_text_service, init_without_prefs) {
  prv_set_prefs(false, true);
  send_text_service_init();
  pbl_test_assert(!send_text_service_is_send_text_supported());
  pbl_test_assert_eq(ios_notif_pref_db_free_prefs_fake.call_count, 0);
}

PBL_TEST(send_text_service, init_without_reply_action) {
  prv_set_prefs(true, false);
  send_text_service_init();
  pbl_test_assert(!send_text_service_is_send_text_supported());
  pbl_test_assert_eq(ios_notif_pref_db_free_prefs_fake.call_count, 1);
}

PBL_TEST(send_text_service, updates_on_its_key) {
  prv_set_prefs(false, false);
  send_text_service_init();
  pbl_test_assert(!send_text_service_is_send_text_supported());

  prv_set_prefs(true, true);
  prv_blobdb_event(BlobDBIdiOSNotifPref, BlobDBEventTypeInsert, SEND_TEXT_NOTIF_PREF_KEY);
  pbl_test_assert(send_text_service_is_send_text_supported());

  prv_set_prefs(false, false);
  prv_blobdb_event(BlobDBIdiOSNotifPref, BlobDBEventTypeDelete, SEND_TEXT_NOTIF_PREF_KEY);
  pbl_test_assert(!send_text_service_is_send_text_supported());

  // A flush concerns every key
  prv_set_prefs(true, true);
  prv_blobdb_event(BlobDBIdiOSNotifPref, BlobDBEventTypeFlush, nullptr);
  pbl_test_assert(send_text_service_is_send_text_supported());
}

PBL_TEST(send_text_service, ignores_other_events) {
  prv_set_prefs(true, true);
  send_text_service_init();
  const int lookups = ios_notif_pref_db_get_prefs_fake.call_count;

  prv_set_prefs(false, false);
  prv_blobdb_event(BlobDBIdiOSNotifPref, BlobDBEventTypeInsert, "com.apple.MobileSMS");
  prv_blobdb_event(BlobDBIdNotifs, BlobDBEventTypeInsert, SEND_TEXT_NOTIF_PREF_KEY);
  prv_blobdb_event(BlobDBIdPins, BlobDBEventTypeFlush, nullptr);
  // A key shorter than the one looked for
  prv_blobdb_event(BlobDBIdiOSNotifPref, BlobDBEventTypeInsert, "com");
  pbl_test_assert_eq(ios_notif_pref_db_get_prefs_fake.call_count, lookups);
  pbl_test_assert(send_text_service_is_send_text_supported());
}

PBL_TEST(send_text_service, lost_changes_read_again) {
  prv_set_prefs(false, false);
  send_text_service_init();
  pbl_test_assert(!send_text_service_is_send_text_supported());

  prv_set_prefs(true, true);
  prv_blobdb_changes_lost();
  pbl_test_assert(send_text_service_is_send_text_supported());
}
