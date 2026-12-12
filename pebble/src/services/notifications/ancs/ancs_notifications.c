/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/bluetooth/ancs.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pebble/services/blob_db/chat_db.h>
#include <pbl/util/math.h>
#include <pbl/util/pstring.h>

#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/notifications/ancs/ancs_filtering.h>
#include <pebble/services/notifications/ancs/ancs_item.h>
#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/notifications/ancs/ancs_notifications_util.h>
#include <pebble/services/notifications/ancs/ancs_phone_call.h>
#include <pebble/services/notifications/ancs/nexmo.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/services/timeline/timeline_resources.h>

PBL_LOG_MODULE_DECLARE(service_notifications, CONFIG_SERVICE_NOTIFICATIONS_LOG_LEVEL);

static const Uuid uuid_reminders_data_source = UUID_REMINDERS_DATA_SOURCE;
static const Uuid uuid_calendar_data_source = UUID_CALENDAR_DATA_SOURCE;

// Recovered notifications posted before the session was lost (minus some slack for ones in
// flight) were already delivered or deliberately dropped.
#define RECOVERED_SESSION_LOST_SLACK_S 60
// Recovered notifications older than this are stored without alerting.
#define RECOVERED_ALERT_MAX_AGE_S (5 * 60)

static time_t s_session_lost_time;

// Tells the phone app which iOS app just posted a notification, so it can fetch that app's new
// data in the background (an iOS app can't see other apps' notifications). Only the app ID is
// sent, never the content.
#define ANCS_EVENT_NEW_NOTIFICATION 0x01

static void prv_announce_to_phone(const struct pbl_bt_ancs_attr *app_id) {
  const uint8_t header[] = {ANCS_EVENT_NEW_NOTIFICATION, PBL_MIN(app_id->len, UINT8_MAX)};
  // Never wait for buffer space: the notification matters more than the phone hearing of it.
  struct pbl_pp_send_buffer *sb = pbl_pp_send_buffer_begin(
      pbl_pp_session_get_system(), PBL_PP_ENDPOINT_ANCS_EVENT, sizeof(header) + header[1], 0);
  if (!sb) {
    return; // no phone app connected, or no room
  }
  pbl_pp_send_buffer_write(sb, header, sizeof(header));
  pbl_pp_send_buffer_write(sb, app_id->value, header[1]);
  pbl_pp_send_buffer_end(sb);
}

static void prv_dismiss_notification(const TimelineItem *notification) {
  const TimelineItemAction *action = timeline_item_find_dismiss_action(notification);

  if (action) {
    timeline_invoke_action(notification, action, nullptr);
  } else {
    char uuid_buffer[UUID_STRING_BUFFER_LENGTH];
    uuid_to_string(&notification->header.id, uuid_buffer);
    PBL_LOG_ERR("Failed to load action for dismissal from %s", uuid_buffer);
  }
}

static void prv_handle_new_ancs_notif(TimelineItem *notification, bool alert) {
  uuid_generate(&notification->header.id);
  if (alert) {
    notifications_add_notification(notification);
  } else {
    notification_storage_store(notification);
  }
  timeline_item_destroy(notification);
}

static void prv_handle_ancs_update(TimelineItem *notification,
                                   CommonTimelineItemHeader *existing_header) {
  if (existing_header->dismissed) {
    // this should be dismissed from iOS. Dismiss it again
    PBL_LOG_DBG("ANCS notification already dismissed, dismissing again: %" PRIu32,
                notification->header.ancs_uid);
    prv_dismiss_notification(notification);
  }

  notification->header.status = existing_header->status;
  notification->header.id = existing_header->id;

  // Replace existing version of the notification
  notification_storage_remove(&notification->header.id);
  notification_storage_store(notification);

  // we won't use this anywhere, free up the memory
  timeline_item_destroy(notification);
}

static time_t prv_get_timestamp_from_ancs_date(const struct pbl_bt_ancs_attr *date,
                                               const struct pbl_bt_ancs_attr *app_id) {
  time_t timestamp = ancs_notifications_util_parse_timestamp(date);
  if (timestamp == 0) {
    // Another ANCS / iOS quirk, some apps (i.e. the Phone app)
    // send an invalid-length string as date...
    // Apple rdar://19639333
    timestamp = pbl_realtime();

    // copy out app ID to a char buffer
    char app_id_buffer[app_id->len + 1];
    ancs_attr_to_cstring(app_id, app_id_buffer);
    PBL_LOG_WRN("No valid date. Offending iOS app: %s", app_id_buffer);
  }

  return timestamp;
}

static bool prv_calendar_reminder_filter(SerializedTimelineItemHeader *hdr, void *context) {
  // Check that the data source is the calendar app
  TimelineItem pin;
  pin_db_read_item_header(&pin, &hdr->common.parent_id);
  if (uuid_equal(&pin.header.parent_id, &uuid_calendar_data_source)) {
    return true;
  }
  return false;
}

static bool prv_should_ignore_because_calendar_reminder(const struct pbl_bt_ancs_attr *app_id,
                                                        time_t timestamp,
                                                        const struct pbl_bt_ancs_attr *title) {
  if (!ancs_attr_equal_cstring(app_id, IOS_CALENDAR_APP_ID)) {
    return false;
  }

  // If reminder database is empty, we can't have any calendar reminders
  if (reminder_db_is_empty()) {
    return false;
  }

  // copy out calendar event title to a char buffer
  char calendar_title_buffer[title->len + 1];
  ancs_attr_to_cstring(title, calendar_title_buffer);

  TimelineItem reminder;

  // Check if we have a matching reminder for this calendar event
  if (reminder_db_find_by_timestamp_title(timestamp, calendar_title_buffer,
                                          prv_calendar_reminder_filter, &reminder)) {
    timeline_item_free_allocated_buffer(&reminder);
    return true;
  }

  return false;
}

static bool prv_reminder_filter(SerializedTimelineItemHeader *hdr, void *context) {
  // Check that the data source is the reminders app
  TimelineItem pin;
  pin_db_read_item_header(&pin, &hdr->common.parent_id);
  if (uuid_equal(&pin.header.parent_id, &uuid_reminders_data_source)) {
    return true;
  }
  return false;
}

static bool prv_should_ignore_because_time_reminder(
    const struct pbl_bt_ancs_attr *app_id, time_t timestamp, const struct pbl_bt_ancs_attr *title,
    uint32_t uid, const struct pbl_bt_ancs_attr *attr_action_neg) {
  if (!ancs_attr_equal_cstring(app_id, IOS_REMINDERS_APP_ID)) {
    return false;
  }

  // copy out reminder title to a char buffer
  char reminder_title_buffer[title->len + 1];
  ancs_attr_to_cstring(title, reminder_title_buffer);

  TimelineItem reminder;

  // If we found an existing reminder, replace its dismiss action with ancs negative action
  if (reminder_db_find_by_timestamp_title(timestamp, reminder_title_buffer, prv_reminder_filter,
                                          &reminder)) {
    ancs_item_update_dismiss_action(&reminder, uid, attr_action_neg);

    // Overwrite the existing item and notify system that reminder was updated
    reminder_db_insert_item(&reminder);
    timeline_item_free_allocated_buffer(&reminder);
    return true;
  }
  return false;
}

static bool prv_find_existing_notification(TimelineItem *notification,
                                           CommonTimelineItemHeader *existing_header_out) {
  // iOS' Calendar app uses the timestamp of the ANCS notification for the time of the event, not
  // the time the notification was sent. If a calendar event has multiple notifications, for
  // example, 15 mins before and 5 minutes before, ANCS will send 2x ANCS notifications. Because our
  // dupe detection is based on the ANCS timestamp field, it filters out any calendar event reminder
  // following the initial one. Therefore, skip dupe filtering for ANCS notifications from the
  // calendar app. Also note that the 1st will be "removed" by ANCS as the 2nd gets sent out.
  // Therefore, we do not need to do anything special to "clean up" any previous reminders for the
  // same event.
  if (notification->header.layout == LayoutIdCalendar) {
    return false;
  }

  // Check if the notification is a duplicate/update
  return notification_storage_find_ancs_notification_by_timestamp(notification,
                                                                  existing_header_out);
}

static bool prv_should_ignore_because_duplicate(TimelineItem *notification,
                                                CommonTimelineItemHeader *existing_header) {
  return (notification->header.ancs_uid == existing_header->ancs_uid);
}

static bool prv_should_ignore_because_apple_mail_dot_app_bug(
    const struct pbl_bt_ancs_attr *app_id, const struct pbl_bt_ancs_attr *message) {
  // Apple's Mail.app sometimes sends a notification with "Loading..." or
  // "This message has no content." when Mail.app is still fetching the body of the email.
  // Obviously this only works around the issue when the language is set to English.
  if (!ancs_attr_equal_cstring(app_id, IOS_MAIL_APP_ID)) {
    return false;
  }
  static const char loading_str[] = "Loading\xe2\x80\xa6";
  if (ancs_attr_equal_cstring(message, loading_str)) {
    return true;
  }
  static const char no_content_str[] = "This message has no content.";
  if (ancs_attr_equal_cstring(message, no_content_str)) {
    return true;
  }
  return false;
}

static bool prv_attr_contains_cstring(const struct pbl_bt_ancs_attr *attr, const char *needle) {
  if (!attr || !needle) {
    return false;
  }
  const size_t needle_len = strlen(needle);
  if (needle_len == 0 || attr->len < needle_len) {
    return false;
  }
  for (size_t i = 0; i <= attr->len - needle_len; i++) {
    if (memcmp(attr->value + i, needle, needle_len) == 0) {
      return true;
    }
  }
  return false;
}

static bool prv_should_ignore_because_shortcuts_rollup(const struct pbl_bt_ancs_attr *app_id,
                                                       const struct pbl_bt_ancs_attr *title,
                                                       const struct pbl_bt_ancs_attr *message) {
  if (!app_id) {
    return false;
  }
  if (ancs_attr_equal_cstring(app_id, IOS_PEBBLE_APP_ID) &&
      message && ancs_attr_equal_cstring(message, "Pebble Chat sync")) {
    return true;
  }
  if (!ancs_attr_equal_cstring(app_id, IOS_SHORTCUTS_APP_ID)) {
    return false;
  }
  // Background automation rollups and running-automation banners posted by iOS VoiceShortcuts
  // across supported locales. Check both title and message because iOS 15+ places "Running your
  // automation" in the notification title.
  static const char *const k_patterns[] = {
    "recently ran in the background",
    "k\xc3\xbc" "rzlich im Hintergrund ausgef\xc3\xbc" "hrt",
    "en segundo plano recientemente",
    "r\xc3\xa9" "cemment en arri\xc3\xa8" "re-plan",
    "in background di recente",
    "\xe6\x9c\x80\xe8\xbf\x91\xe3\x83\x90\xe3\x83\x83\xe3\x82\xaf\xe3\x82\xb0\xe3\x83\xa9\xe3\x82\xa6\xe3\x83\xb3\xe3\x83\x89\xe3\x81\xa7\xe5\xae\x9f\xe8\xa1\x8c\xe3\x81\x95\xe3\x82\x8c\xe3\x81\xbe\xe3\x81\x97\xe3\x81\x9f",
    "recentemente em segundo plano",
    "\xe6\x9c\x80\xe8\xbf\x91\xe5\x9c\xa8\xe5\x90\x8e\xe5\x8f\xb0\xe8\xbf\x90\xe8\xa1\x8c\xe8\xbf\x87",
    "Running your automation",
    "deine Automation l\xc3\xa4" "uft",
    "tu automatizaci\xc3\xb3" "n",
    "votre automatisation",
    "la tua automazione",
    "\xe3\x82\xaa\xe3\x83\xbc\xe3\x83\x88\xe3\x83\xa1\xe3\x83\xbc\xe3\x82\xb7\xe3\x83\xa7\xe3\x83\xb3\xe3\x82\x92\xe5\xae\x9f\xe8\xa1\x8c\xe4\xb8\xad",
    "A executar a automatiza\xc3\xa7\xc3\xa3" "o",
    "Executando sua automa\xc3\xa7\xc3\xa3" "o",
    "\xe6\xad\xa3\xe5\x9c\xa8\xe8\xbf\x90\xe8\xa1\x8c\xe4\xbd\xa0\xe7\x9a\x84\xe8\x87\xaa\xe5\x8a\xa8\xe5\x8c\x96",
  };
  for (size_t i = 0; i < sizeof(k_patterns) / sizeof(k_patterns[0]); i++) {
    if (prv_attr_contains_cstring(title, k_patterns[i]) ||
        prv_attr_contains_cstring(message, k_patterns[i])) {
      return true;
    }
  }
  return false;
}

static bool prv_should_ignore_because_stale(time_t timestamp) {
  static const time_t MAXIMUM_NOTIFY_TIME = 2 * 60 * 60; // 2 hours
  static const time_t INVALID_TIME = ~0;

  const time_t now = pbl_realtime();
  // Ignore notifications older than 2 hours (Mail.app Fetch can be set to hourly). Location based
  // reminders come with an invalid timestamp.
  if (timestamp < (now - MAXIMUM_NOTIFY_TIME) && timestamp != INVALID_TIME) {
    PBL_LOG_DBG("Not presenting stale notif (ts=%ld)", (long)timestamp);
    return true;
  }

  return false;
}

static bool prv_should_ignore_because_not_missed(bool has_valid_date, time_t timestamp) {
  // Without a date the notification can't be placed relative to the disconnection.
  if (!has_valid_date || s_session_lost_time == 0) {
    return true;
  }
  return timestamp < (s_session_lost_time - RECOVERED_SESSION_LOST_SLACK_S);
}

static bool prv_should_ignore_because_muted(const iOSNotifPrefs *app_notif_prefs) {
  return ancs_filtering_is_muted(app_notif_prefs);
}

static bool prv_should_ignore_notification(uint32_t uid, time_t timestamp, uint8_t category,
                                           const struct pbl_bt_ancs_attr *const *notif_attributes,
                                           iOSNotifPrefs *app_notif_prefs) {
  const struct pbl_bt_ancs_attr *app_id = notif_attributes[ANCS_NOTIF_ATTR_APP_ID];
  const struct pbl_bt_ancs_attr *message = notif_attributes[ANCS_NOTIF_ATTR_MESSAGE];
  const struct pbl_bt_ancs_attr *title = notif_attributes[ANCS_NOTIF_ATTR_TITLE];
  const struct pbl_bt_ancs_attr *subtitle = notif_attributes[ANCS_NOTIF_ATTR_SUBTITLE];
  const struct pbl_bt_ancs_attr *negative_action =
      notif_attributes[ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL];

  if (prv_should_ignore_because_muted(app_notif_prefs)) {
    char app_id_buffer[app_id->len + 1];
    ancs_attr_to_cstring(app_id, app_id_buffer);

    PBL_LOG_DBG("Ignoring notification from <%s>: Muted", app_id_buffer);
    return true;
  }

  // At a computer, the user reads Beeper and WeChat there (the phone writes the hold); calls ring
  if (category != PBL_BT_ANCS_CATEGORY_INCOMING_CALL && category != PBL_BT_ANCS_CATEGORY_MISSED_CALL &&
      app_id && chat_db_is_held((const char *)app_id->value, app_id->len, pbl_realtime())) {
    PBL_LOG_DBG("Ignoring notification: user at a computer");
    return true;
  }

  if (ancs_filtering_matches_rules(app_notif_prefs, title, subtitle, message)) {
    char app_id_buffer[app_id->len + 1];
    ancs_attr_to_cstring(app_id, app_id_buffer);

    PBL_LOG_DBG("Ignoring notification from <%s>: Matched filtering rule", app_id_buffer);
    return true;
  }

  // filter out mail buggy mail messages
  if (prv_should_ignore_because_apple_mail_dot_app_bug(app_id, message)) {
    PBL_LOG_ERR("Ignoring ANCS notification because Mail.app bug");
    return true;
  }

  // filter out iOS Shortcuts background automation rollup summaries and internal Chat sync triggers
  if (prv_should_ignore_because_shortcuts_rollup(app_id, title, message)) {
    PBL_LOG_DBG("Ignoring ANCS notification: Shortcuts automation rollup");
    return true;
  }

  // Calendar and time-based Reminders app reminders are handled through the mobile app and are
  // added to reminder_db, so we filter them out to avoid doubling up. Notifications from other
  // apps and location-based reminder are handled as regular notifications.

  // filter out extraneous calendar messages
  if (prv_should_ignore_because_calendar_reminder(app_id, timestamp, title)) {
    PBL_LOG_DBG("Ignoring ANCS calendar notification because reminders are set");
    return true;
  }

  // filter out time based reminder notifications
  if (prv_should_ignore_because_time_reminder(app_id, timestamp, title, uid, negative_action)) {
    PBL_LOG_DBG(
        "Ignoring ANCS reminders notification because existing "
        "time-based reminder was found in db");
    return true;
  }

  // filter out super-old notifications
  if (prv_should_ignore_because_stale(timestamp)) {
    return true;
  }

  return false;
}

void ancs_notifications_handle_message(const struct pbl_bt_ancs_notif *notif, bool is_recovered,
                                       const struct pbl_bt_ancs_attr *const *notif_attributes,
                                       const struct pbl_bt_ancs_attr *const *app_attributes) {
  PBL_ASSERTN(notif_attributes && app_attributes);

  const uint32_t uid = notif->uid;

  const struct pbl_bt_ancs_attr *app_id = notif_attributes[ANCS_NOTIF_ATTR_APP_ID];
  if (!app_id || app_id->len == 0) {
    PBL_LOG_ERR("Can't handle notifications without an app id");
    return;
  }

  const struct pbl_bt_ancs_attr *title = notif_attributes[ANCS_NOTIF_ATTR_TITLE];
  const struct pbl_bt_ancs_attr *display_name = app_attributes[ANCS_APP_ATTR_DISPLAY_NAME];
  const struct pbl_bt_ancs_attr *date = notif_attributes[ANCS_NOTIF_ATTR_DATE];
  const struct pbl_bt_ancs_attr *message = notif_attributes[ANCS_NOTIF_ATTR_MESSAGE];

  if (!is_recovered) {
    // Before the watch's own filters: muting an app on the watch shouldn't stop its phone app
    // from syncing.
    prv_announce_to_phone(app_id);
  }

  iOSNotifPrefs *app_notif_prefs = ios_notif_pref_db_get_prefs(app_id->value, app_id->len);
  ancs_filtering_record_app(&app_notif_prefs, app_id, display_name, title);

  if (nexmo_is_reauth_sms(app_id, message)) {
    nexmo_handle_reauth_sms(uid, app_id, message, app_notif_prefs);
    goto cleanup;
  }

  const time_t timestamp = prv_get_timestamp_from_ancs_date(date, app_id);

  if (prv_should_ignore_notification(uid, timestamp, notif->category, notif_attributes, app_notif_prefs)) {
    goto cleanup;
  }

  if (is_recovered) {
    const bool has_valid_date = date && (ancs_notifications_util_parse_timestamp(date) != 0);
    if (prv_should_ignore_because_not_missed(has_valid_date, timestamp)) {
      PBL_LOG_DBG("Ignoring pre-existing ANCS notification: %" PRIu32, uid);
      goto cleanup;
    }
  }

  // If this is an incoming call, let the phone service handle it
  // It would be nice to handle FaceTime calls with the phone service but it doesn't look like we
  // can.
  const bool is_notification_from_phone_app = ancs_notifications_util_is_phone(app_id);
  const bool has_incoming_call_property = (notif->category == PBL_BT_ANCS_CATEGORY_INCOMING_CALL);
  const bool has_missed_call_property = (notif->category == PBL_BT_ANCS_CATEGORY_MISSED_CALL);
  if (is_notification_from_phone_app) {
    if (has_incoming_call_property) {
      ancs_phone_call_handle_incoming(uid, notif_attributes);
      goto cleanup;
    }

    // When declining a phone call from the Phone UI we still get a missed call notification
    // with a different UID. We don't want to show a missed call notification / pin in this case.
    if (has_missed_call_property && ancs_phone_call_should_ignore_missed_calls()) {
      PBL_LOG_DBG("Ignoring missed call");
      goto cleanup;
    }
  }

  // add a notification
  const ANCSAppMetadata *app_metadata = ancs_notifications_util_get_app_metadata(app_id);
  TimelineItem *notification = ancs_item_create_and_populate(
      notif_attributes, app_attributes, app_metadata, app_notif_prefs, timestamp, notif);
  if (!notification) {
    goto cleanup;
  }
  notification->header.ancs_uid = uid;
  notification->header.type = TimelineItemTypeNotification;
  notification->header.layout = LayoutIdNotification;
  notification->header.ancs_notif = true;
  notification->header.silent = ((notif->flags & PBL_BT_ANCS_FLAG_SILENT) != 0);

  notification_storage_lock();
  // filter out duplicate notifications
  CommonTimelineItemHeader existing_header;
  if (prv_find_existing_notification(notification, &existing_header)) {
    if (prv_should_ignore_because_duplicate(notification, &existing_header)) {
      PBL_LOG_DBG("Duplicate ANCS notification: %" PRIu32, uid);
      timeline_item_destroy(notification);
      notification_storage_unlock();
      goto cleanup;
    }
    PBL_LOG_DBG("Updating ANCS notification: %" PRIu32, uid);
    prv_handle_ancs_update(notification, &existing_header);
  } else {
    const bool alert = !is_recovered || (timestamp >= (pbl_realtime() - RECOVERED_ALERT_MAX_AGE_S));
    PBL_LOG_DBG("New ANCS notification: %" PRIu32 " (recovered=%d, alert=%d)", uid, is_recovered,
                alert);
    prv_handle_new_ancs_notif(notification, alert);
  }

  notification_storage_unlock();

  // if missed call, also add a pin
  if (is_notification_from_phone_app && has_missed_call_property) {
    TimelineItem *missed_call_pin = ancs_item_create_and_populate(
        notif_attributes, app_attributes, app_metadata, app_notif_prefs, timestamp, notif);
    if (missed_call_pin == nullptr) {
      goto cleanup;
    }
    timeline_add_missed_call_pin(missed_call_pin, uid);
    timeline_item_destroy(missed_call_pin);
  }

cleanup:
  ios_notif_pref_db_free_prefs(app_notif_prefs);
}

void ancs_notifications_handle_session_lost(void) {
  s_session_lost_time = pbl_realtime();
}

void ancs_notifications_handle_notification_removed(const struct pbl_bt_ancs_notif *notif) {
  const uint32_t ancs_uid = notif->uid;

  Uuid *notification_id = pbl_malloc_check(sizeof(Uuid));

  if (notification_storage_find_ancs_notification_id(ancs_uid, notification_id)) {
    PBL_LOG_DBG("Notification removed from notification centre: (UID: %" PRIu32 ")", ancs_uid);
    notification_storage_set_status(notification_id, TimelineItemStatusDismissed);

    notifications_handle_notification_acted_upon(notification_id);
  } else {
    // notification_id is passed into an event if a matching notification was found, so it will
    // be freed by the system later
    pbl_free(notification_id);
  }

  if (notif->category == PBL_BT_ANCS_CATEGORY_INCOMING_CALL) {
    ancs_phone_call_handle_removed(ancs_uid);
  }
}

void ancs_notifications_handle_access_denied(void) {
  AttributeList attr_list = {};
  attribute_list_add_cstring(&attr_list, AttributeIdTitle,
                             pbl_i18n_get("iPhone Notifications Blocked", &attr_list));
  attribute_list_add_cstring(
      &attr_list, AttributeIdBody,
      pbl_i18n_get("Your iPhone is not sharing notifications with this watch. On your iPhone, open "
                   "Settings > Bluetooth, tap the (i) next to your Pebble and turn on Share System "
                   "Notifications.",
                   &attr_list));
  attribute_list_add_uint32(&attr_list, AttributeIdIconTiny, TIMELINE_RESOURCE_GENERIC_WARNING);
  attribute_list_add_uint8(&attr_list, AttributeIdBgColor, GColorOrangeARGB8);

  TimelineItem *item = timeline_item_create_with_attributes(
      pbl_realtime(), 0, TimelineItemTypeNotification, LayoutIdNotification, &attr_list, nullptr);
  pbl_i18n_free_all(&attr_list);
  attribute_list_destroy_list(&attr_list);
  if (!item) {
    return;
  }
  notifications_add_notification(item);
  timeline_item_destroy(item);
}
