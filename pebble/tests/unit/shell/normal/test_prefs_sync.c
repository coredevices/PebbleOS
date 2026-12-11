/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/event_service_client.h>
#include <fff.h>
#include <kernel/events.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/settings_blob_db.h>
#include <pebble/services/blob_db/sync.h>
#include <shell/normal/prefs_sync.h>

FAKE_VOID_FUNC(event_service_client_subscribe, EventServiceInfo *);
FAKE_VOID_FUNC(event_service_client_unsubscribe, EventServiceInfo *);
FAKE_VALUE_FUNC(bool, settings_blob_db_phone_supports_sync);
FAKE_VALUE_FUNC(int, blob_db_sync_db, BlobDBId);

#define FAKES(FAKE)                          \
  FAKE(event_service_client_subscribe)       \
  FAKE(event_service_client_unsubscribe)     \
  FAKE(settings_blob_db_phone_supports_sync) \
  FAKE(blob_db_sync_db)

static EventServiceInfo *prv_subscription(PebbleEventType type) {
  for (unsigned int i = 0; i < event_service_client_subscribe_fake.call_count; i++) {
    EventServiceInfo *info = event_service_client_subscribe_fake.arg0_history[i];
    if (info->type == type) {
      return info;
    }
  }
  pbl_test_fail("no subscription to %d", type);
  return NULL;
}

static void prv_connection(bool connected) {
  PebbleEvent e = {.type = PEBBLE_BT_CONNECTION_DEBOUNCED_EVENT};
  e.bluetooth.comm_session_event.is_open = connected;
  EventServiceInfo *info = prv_subscription(PEBBLE_BT_CONNECTION_DEBOUNCED_EVENT);
  info->handler(&e, info->context);
}

static void prv_capabilities(bool settings_sync_changed) {
  PebbleEvent e = {.type = PEBBLE_CAPABILITIES_CHANGED_EVENT};
  e.capabilities.flags_diff.settings_sync_support = settings_sync_changed;
  EventServiceInfo *info = prv_subscription(PEBBLE_CAPABILITIES_CHANGED_EVENT);
  info->handler(&e, info->context);
}

PBL_TEST_SETUP(prefs_sync) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  prefs_sync_init();
}

PBL_TEST_TEARDOWN(prefs_sync) {
  prefs_sync_deinit();
}

PBL_TEST(prefs_sync, init_subscribes_once) {
  pbl_test_assert_eq(event_service_client_subscribe_fake.call_count, 2);
  prefs_sync_init();
  pbl_test_assert_eq(event_service_client_subscribe_fake.call_count, 2);

  prefs_sync_deinit();
  pbl_test_assert_eq(event_service_client_unsubscribe_fake.call_count, 2);
  prefs_sync_deinit();
  pbl_test_assert_eq(event_service_client_unsubscribe_fake.call_count, 2);
}

PBL_TEST(prefs_sync, syncs_on_connection) {
  settings_blob_db_phone_supports_sync_fake.return_val = true;
  prv_connection(true);
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 1);
  pbl_test_assert_eq(blob_db_sync_db_fake.arg0_val, BlobDBIdSettings);

  prv_connection(false);
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 1);
}

PBL_TEST(prefs_sync, waits_for_the_phone_capability) {
  prv_connection(true);
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);

  // another capability changed
  settings_blob_db_phone_supports_sync_fake.return_val = true;
  prv_capabilities(false);
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);

  prv_capabilities(true);
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 1);
}

PBL_TEST(prefs_sync, capability_while_disconnected) {
  settings_blob_db_phone_supports_sync_fake.return_val = true;
  prv_capabilities(true);
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);
}

PBL_TEST(prefs_sync, manual_trigger) {
  // not connected
  settings_blob_db_phone_supports_sync_fake.return_val = true;
  prefs_sync_trigger();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);

  // phone without support
  settings_blob_db_phone_supports_sync_fake.return_val = false;
  prv_connection(true);
  prefs_sync_trigger();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);

  settings_blob_db_phone_supports_sync_fake.return_val = true;
  prefs_sync_trigger();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 1);

  // not initialized
  prefs_sync_deinit();
  prefs_sync_trigger();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 1);
}
