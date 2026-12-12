/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>
#include <pebble/services/app_session.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/send_text_service.h>

static bool s_has_send_text_reply_action = false;

static bool prv_has_send_text_reply_action(void) {
  iOSNotifPrefs *notif_prefs = ios_notif_pref_db_get_prefs((uint8_t *)SEND_TEXT_NOTIF_PREF_KEY,
                                                           strlen(SEND_TEXT_NOTIF_PREF_KEY));
  if (!notif_prefs) {
    return false;
  }

  bool has_reply_action =
      (timeline_item_action_group_find_reply_action(&notif_prefs->action_group) != nullptr);

  ios_notif_pref_db_free_prefs(notif_prefs);
  return has_reply_action;
}

static void prv_blobdb_event_handler(void *data, void *context) {
  struct blob_db_change change;
  if (!blob_db_get_change(data, &change)) {
    return;
  }
  const PebbleBlobDBEvent *blobdb_event = &change.event;
  if (change.lost) {
    s_has_send_text_reply_action = prv_has_send_text_reply_action();
    return;
  }
  if (blobdb_event->db_id != BlobDBIdiOSNotifPref) {
    return;
  }

  if (blobdb_event->type != BlobDBEventTypeFlush &&
      (blobdb_event->key_len < (int)strlen(SEND_TEXT_NOTIF_PREF_KEY) ||
       memcmp(blobdb_event->key, (uint8_t *)SEND_TEXT_NOTIF_PREF_KEY,
              strlen(SEND_TEXT_NOTIF_PREF_KEY)))) {
    return;
  }

  s_has_send_text_reply_action = prv_has_send_text_reply_action();
}

void send_text_service_init(void) {
  // Save the initial state
  s_has_send_text_reply_action = prv_has_send_text_reply_action();
  ;

  // Register for updates
  static struct pbl_wire_subscriber s_blob_db_subscriber = {
    .chan = &blob_db_chan,
    .fn = prv_blobdb_event_handler,
  };
  pbl_wire_subscribe(&s_blob_db_subscriber);
}

bool send_text_service_is_send_text_supported(void) {
  struct pbl_pp_capabilities capabilities;
  app_session_get_system_capabilities(&capabilities);

  return (capabilities.send_text_support && s_has_send_text_reply_action);
}
