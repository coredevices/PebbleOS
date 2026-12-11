/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>
#include <pebble/services/blob_db/settings_blob_db.h>
#include <pebble/services/blob_db/sync.h>
#include <shell/normal/prefs_sync.h>

FAKE_VOID_FUNC(event_service_client_subscribe, EventServiceInfo *);
FAKE_VALUE_FUNC(bool, settings_blob_db_phone_supports_sync);
FAKE_VALUE_FUNC(int, blob_db_sync_db, BlobDBId);

#define FAKES(FAKE)                          \
  FAKE(event_service_client_subscribe)       \
  FAKE(settings_blob_db_phone_supports_sync) \
  FAKE(blob_db_sync_db)

// The module subscribes once for the whole run.
static EventServiceInfo *s_connection_info;
static EventServiceInfo *s_capabilities_info;

static void prv_subscribe(EventServiceInfo *info) {
  if (info->type == PEBBLE_BT_CONNECTION_DEBOUNCED_EVENT) {
    s_connection_info = info;
  } else if (info->type == PEBBLE_CAPABILITIES_CHANGED_EVENT) {
    s_capabilities_info = info;
  }
}

static void prv_connection(bool connected) {
  PebbleEvent e = {.type = PEBBLE_BT_CONNECTION_DEBOUNCED_EVENT};
  e.bluetooth.comm_session_event.is_open = connected;
  s_connection_info->handler(&e, s_connection_info->context);
}

static void prv_capabilities(bool settings_sync_changed) {
  PebbleEvent e = {.type = PEBBLE_CAPABILITIES_CHANGED_EVENT};
  e.capabilities.flags_diff.settings_sync_support = settings_sync_changed;
  s_capabilities_info->handler(&e, s_capabilities_info->context);
}

PBL_TEST_SETUP(prefs_sync) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  event_service_client_subscribe_fake.custom_fake = prv_subscribe;
  prefs_sync_init();
  pbl_test_assert(s_connection_info);
  pbl_test_assert(s_capabilities_info);
  prv_connection(false);
}

PBL_TEST(prefs_sync, init_subscribes_once) {
  const unsigned int count = event_service_client_subscribe_fake.call_count;
  prefs_sync_init();
  pbl_test_assert_eq(event_service_client_subscribe_fake.call_count, count);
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
