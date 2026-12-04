/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pbl/util/string.h>

#include <applib/graphics/utf8.h>
#include <pebble/services/notifications/ancs/ancs_item.h>
#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/notifications/ancs/ancs_notifications_util.h>
#include <pebble/services/timeline/notification_layout.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <resource/resource_storage_impl.h>

PBL_LOG_MODULE_DECLARE(service_notifications, CONFIG_SERVICE_NOTIFICATIONS_LOG_LEVEL);

//! Fits the maximum string "sent an attachment" and i18n translations,
//! plus the emoji, newline and quotes when there is a text message in addition to media.
#define MULTIMEDIA_INDICATOR_LENGTH 64
#define MULTIMEDIA_EMOJI            "🎁"

//! This is derived from MAX_RESOURCES_PER_STORE * 2, representing the
//! boundary between system resource IDs and app resource IDs.
#define MAX_SYSTEM_RESOURCE_ID (MAX_RESOURCES_PER_STORE * 2)

// AttributeIdTitle + AttributeIdAncsAction. See prv_fill_native_ancs_action
static const int NUM_NATIVE_ANCS_ACTION_ATTRS = 2;

static const char s_utf8_ellipsis[] = UTF8_ELLIPSIS_STRING;

static int prv_add_ellipsis(char *buffer, int length) {
  // Note: s_utf8_ellipsis is null terminated
  memcpy(&buffer[length], s_utf8_ellipsis, sizeof(s_utf8_ellipsis));
  return strlen(s_utf8_ellipsis);
}

static bool prv_should_add_sender_attr(const struct pbl_bt_ancs_attr *app_id,
                                       const struct pbl_bt_ancs_attr *title) {
  return ((ancs_notifications_util_is_sms(app_id) || ancs_notifications_util_is_phone(app_id)) &&
          title && title->len > 0);
}

//! @param attr The attribute to copy into the buffer
//! @param buffer The buffer into which to copy the value of the attribute. The buffer
//! is assumed to be large enough to contain the string plus an optional
//! ellipsis plus the zero terminator.
//! @param add_ellipsis True if ellipsis must be added to buffer
static char *prv_copy_attr_and_add_ellipsis(const struct pbl_bt_ancs_attr *attr, char *buffer,
                                            bool add_ellipsis) {
  size_t bytes_added = attr->len + 1;
  ancs_attr_to_cstring(attr, buffer);
  if (add_ellipsis) {
    bytes_added += prv_add_ellipsis(buffer, attr->len);
  }
  return buffer + bytes_added;
}

static size_t prv_max_ellipsified_cstring_size(const struct pbl_bt_ancs_attr *attr) {
  if ((attr == nullptr) || (attr->len == 0)) {
    return 0;
  }
  return (size_t)attr->len + strlen(s_utf8_ellipsis) + 1 /* zero terminator */;
}

static uint8_t *prv_add_pstring_to_attribute(uint8_t *buffer,
                                             const struct pbl_bt_ancs_attr *ancs_attr,
                                             int max_length, Attribute *attribute,
                                             AttributeId attribute_id) {
  attribute_init_string(attribute, (char *)buffer, attribute_id);
  return (uint8_t *)prv_copy_attr_and_add_ellipsis(ancs_attr, (char *)buffer,
                                                   (ancs_attr->len == max_length));
}

static uint8_t *prv_add_action_msg_to_attribute(uint8_t *buffer,
                                                const struct pbl_bt_ancs_attr *sender,
                                                int sender_max_length,
                                                const struct pbl_bt_ancs_attr *caption,
                                                int caption_max_length, const char *action_msg,
                                                Attribute *attribute, AttributeId attribute_id) {
  // Sets an attribute to <sender> ' ' <action_msg> ( '\n' '"' <caption> '"' )
  // For example, sender="Huy Tran", action_msg="sent an attachment", caption="Check this out!"
  // The attribute becomes 'Huy Tran sent an attachment\n"Check this out!"'
  attribute_init_string(attribute, (char *)buffer, attribute_id);

  const char *stripped_caption = nullptr;
  char caption_buf[caption ? caption->len + 1 : 0];
  if (caption && caption->len > 0) {
    ancs_attr_to_cstring(caption, caption_buf);
    // Inserting a caption to an image can easily cause accidental leading whitespace
    stripped_caption = string_strip_leading_whitespace(caption_buf);
  }

  const size_t max_msg_length = sender->len + (stripped_caption ? strlen(stripped_caption) : 0) +
                                MULTIMEDIA_INDICATOR_LENGTH + strlen(s_utf8_ellipsis) + 1;

  // Sender and action message
  int pos = snprintf((char *)buffer, max_msg_length, "%.*s %s", sender->len, (char *)sender->value,
                     action_msg);
  if (pos < (int)max_msg_length && stripped_caption && !PBL_IS_EMPTY_STRING(stripped_caption)) {
    // Quoted caption
    pos += snprintf((char *)buffer + pos, max_msg_length - pos, "\n\"%s\"", stripped_caption);
    if (caption->len == caption_max_length) {
      // Overwrite the last quote with ellipsis
      const size_t quote_len = 1;
      pos += prv_add_ellipsis((char *)buffer, pos - quote_len);
    }
  }
  return buffer + pos + 1;
}

static int prv_set_multimedia_action_msg(char *buffer, size_t length) {
  const char *emoji_str = PBL_IF_RECT_ELSE(" " MULTIMEDIA_EMOJI, "\n" MULTIMEDIA_EMOJI);
  return snprintf(buffer, length, "%s%s", pbl_i18n_get("sent an attachment", __FILE__), emoji_str);
}

//! @param buffer Pointer to a buffer large enough to hold all attribute strings required by
//! the action. If buffer points to null, a new buffer will be allocated
//! @param action The timeline item action to fill in
//! @param ancs_action_id The ANCS action id (positive or negative action)
//! @param title The ANCS title attribute of the notification
//! @param app_id The ANCS app id attribute of the notification
//! @param is_voice_mail Whether the notification is a voicemail
//! @return Pointer to the end of the buffer (*buffer + size of strings)
static uint8_t *prv_fill_native_ancs_action(uint8_t **buffer, TimelineItemAction *action,
                                            enum pbl_bt_ancs_action ancs_action_id,
                                            const struct pbl_bt_ancs_attr *title,
                                            const struct pbl_bt_ancs_attr *app_id,
                                            bool is_voice_mail) {
  const bool is_phone_app = ancs_notifications_util_is_phone(app_id);
  is_voice_mail = is_voice_mail && is_phone_app;
  if (ancs_action_id == PBL_BT_ANCS_ACTION_NEGATIVE) {
    action->type =
        is_voice_mail ? TimelineItemActionTypeAncsDelete : TimelineItemActionTypeAncsNegative;
  } else {
    action->type =
        is_phone_app ? TimelineItemActionTypeAncsDial : TimelineItemActionTypeAncsPositive;
  }

  action->attr_list.attributes[0].id = AttributeIdAncsAction;
  action->attr_list.attributes[0].uint8 = ancs_action_id;

  // Allocate a new buffer if none provided
  if (!(*buffer)) {
    *buffer = pbl_malloc_check(prv_max_ellipsified_cstring_size(title));
  }

  uint8_t *rv = prv_add_pstring_to_attribute(*buffer, title, ANCS_ACTION_MAX_LENGTH,
                                             &action->attr_list.attributes[1], AttributeIdTitle);

  // We want to rename the "Clear" action to "Dismiss"
  if (strcmp(action->attr_list.attributes[1].cstring, "Clear") == 0) {
    // We leak this i18n'd string because not leaking it is really hard.
    // We make sure we only ever allocate it once though, so it's not the end of the world.
    action->attr_list.attributes[1].cstring = (char *)pbl_i18n_get("Dismiss", __FILE__);
  }

  // We want to rename the "Dial" action to "Call Back"
  if (strcmp(action->attr_list.attributes[1].cstring, "Dial") == 0) {
    // We leak this i18n'd string because not leaking it is really hard.
    // We make sure we only ever allocate it once though, so it's not the end of the world.
    action->attr_list.attributes[1].cstring = (char *)pbl_i18n_get("Call Back", __FILE__);
  }

  return rv;
}

static uint8_t *prv_fill_pebble_ancs_action(uint8_t **buffer, uint8_t *buf_end,
                                            TimelineItemAction *action,
                                            TimelineItemAction *pbl_action) {
  action->type = pbl_action->type;
  action->id = pbl_action->id;
  Attribute *cur_attribute = &action->attr_list.attributes[0];

  for (int i = 0; i < pbl_action->attr_list.num_attributes; i++) {
    attribute_copy(cur_attribute, &pbl_action->attr_list.attributes[i], buffer, buf_end);
    cur_attribute++;
  }

  return *buffer;
}

static void prv_populate_attributes(
    TimelineItem *item, uint8_t **buffer, const struct pbl_bt_ancs_attr *title,
    const struct pbl_bt_ancs_attr *display_name, const struct pbl_bt_ancs_attr *subtitle,
    const struct pbl_bt_ancs_attr *message, const struct pbl_bt_ancs_attr *app_id,
    const ANCSAppMetadata *app_metadata, const iOSNotifPrefs *notif_prefs, bool has_multimedia) {
  int attr_idx = 0;

  if (prv_should_add_sender_attr(app_id, title)) {
    // Copy the title into the sender attribute so we don't lose it in the multimedia case
    *buffer =
        prv_add_pstring_to_attribute(*buffer, title, ANCS_TITLE_MAX_LENGTH,
                                     &item->attr_list.attributes[attr_idx], AttributeIdSender);
    attr_idx++;
  }

  // The sender is in the title for iMessage
  const struct pbl_bt_ancs_attr *sender = title;
  if (has_multimedia) {
    // Move the title (sender) to the body for MMS
    if (ancs_notifications_util_is_group_sms(app_id, subtitle)) {
      // Promote the subtitle (group name) for Group MMS
      title = subtitle;
      subtitle = nullptr;
    } else {
      title = nullptr;
    }
  }

  if (title && title->len > 0) {
    *buffer = prv_add_pstring_to_attribute(*buffer, title, ANCS_TITLE_MAX_LENGTH,
                                           &item->attr_list.attributes[attr_idx], AttributeIdTitle);
    attr_idx++;
  }
  if (display_name && display_name->len > 0) {
    *buffer =
        prv_add_pstring_to_attribute(*buffer, display_name, ANCS_TITLE_MAX_LENGTH,
                                     &item->attr_list.attributes[attr_idx], AttributeIdAppName);
    attr_idx++;
  }
  if (subtitle && subtitle->len > 0) {
    *buffer =
        prv_add_pstring_to_attribute(*buffer, subtitle, ANCS_SUBTITLE_MAX_LENGTH,
                                     &item->attr_list.attributes[attr_idx], AttributeIdSubtitle);
    attr_idx++;
  }
  if (sender && sender->len > 0 && has_multimedia) {
    char action_msg[MULTIMEDIA_INDICATOR_LENGTH];
    prv_set_multimedia_action_msg(action_msg, sizeof(action_msg));
    *buffer = prv_add_action_msg_to_attribute(
        *buffer, sender, ANCS_TITLE_MAX_LENGTH, message, ANCS_MESSAGE_MAX_LENGTH, action_msg,
        &item->attr_list.attributes[attr_idx], AttributeIdBody);
    attr_idx++;
  } else if (message && message->len > 0) {
    *buffer = prv_add_pstring_to_attribute(*buffer, message, ANCS_MESSAGE_MAX_LENGTH,
                                           &item->attr_list.attributes[attr_idx], AttributeIdBody);
    attr_idx++;
  }
  if (app_id && app_id->len > 0) {
    *buffer = prv_add_pstring_to_attribute(*buffer, app_id, ANCS_APP_ID_MAX_LENGTH,
                                           &item->attr_list.attributes[attr_idx],
                                           AttributeIdiOSAppIdentifier);
    attr_idx++;
  }

  uint32_t icon_id = app_metadata->icon_id;
  if (notif_prefs) {
    uint32_t pref_icon = attribute_get_uint32(&notif_prefs->attr_list, AttributeIdIcon, 0);
    if (pref_icon != 0) {
      if (pref_icon < MAX_SYSTEM_RESOURCE_ID) {
        pref_icon |= SYSTEM_RESOURCE_FLAG;
      }
      icon_id = pref_icon;
    }
  }

  item->attr_list.attributes[attr_idx].id = AttributeIdIconTiny;
  item->attr_list.attributes[attr_idx].uint32 = icon_id;
  attr_idx++;

#if PBL_COLOR
  uint8_t app_color = app_metadata->app_color;
  uint8_t primary_color = 0;
  if (notif_prefs) {
    app_color = attribute_get_uint8(&notif_prefs->attr_list, AttributeIdBgColor, app_color);
    primary_color = attribute_get_uint8(&notif_prefs->attr_list, AttributeIdPrimaryColor, 0);
  }

  if (app_color != 0) {
    item->attr_list.attributes[attr_idx].id = AttributeIdBgColor;
    item->attr_list.attributes[attr_idx].uint8 = app_color;
    attr_idx++;
  }
  if (primary_color != 0) {
    item->attr_list.attributes[attr_idx].id = AttributeIdPrimaryColor;
    item->attr_list.attributes[attr_idx].uint8 = primary_color;
    attr_idx++;
  }
#endif

  if (notif_prefs) {
    const Attribute *vibe = attribute_find(&notif_prefs->attr_list, AttributeIdVibrationPattern);
    if (vibe) {
      item->attr_list.attributes[attr_idx] = *vibe;
      Uint32List *src_list = vibe->uint32_list;
      size_t list_size = Uint32ListSize(src_list->num_values);
      item->attr_list.attributes[attr_idx].uint32_list = (Uint32List *)*buffer;
      memcpy(*buffer, src_list, list_size);
      *buffer += list_size;
      attr_idx++;
    }
  }
}

static bool prv_should_hide_reply_because_group_sms(const TimelineItemAction *action,
                                                    const struct pbl_bt_ancs_attr *app_id,
                                                    const struct pbl_bt_ancs_attr *subtitle) {
  if (action->type != TimelineItemActionTypeAncsResponse) {
    return false;
  }

  return ancs_notifications_util_is_group_sms(app_id, subtitle);
}

static int prv_num_pebble_actions(const TimelineItemActionGroup *pebble_actions,
                                  const struct pbl_bt_ancs_attr *app_id,
                                  const struct pbl_bt_ancs_attr *subtitle) {
  int n = 0;
  for (int i = 0; pebble_actions && i < pebble_actions->num_actions; i++) {
    if (!prv_should_hide_reply_because_group_sms(&pebble_actions->actions[i], app_id, subtitle)) {
      n++;
    }
  }
  return n;
}

static void prv_populate_actions(TimelineItem *item, uint8_t **buffer, uint8_t *buf_end,
                                 const struct pbl_bt_ancs_attr *positive_action,
                                 const struct pbl_bt_ancs_attr *negative_action,
                                 const struct pbl_bt_ancs_attr *subtitle,
                                 const struct pbl_bt_ancs_attr *app_id,
                                 const TimelineItemActionGroup *pebble_actions,
                                 bool is_voice_mail) {
  TimelineItemAction *action = item->action_group.actions;

  // The order the actions get filled is important. See comment in ancs_item_create_and_populate
  // ancs_item_create_and_populate only made room for it when it fits
  const int num_other_actions = (positive_action ? 1 : 0) + (negative_action ? 1 : 0) +
                                prv_num_pebble_actions(pebble_actions, app_id, subtitle);
  if (item->action_group.num_actions > num_other_actions) {
    action->type = TimelineItemActionTypeOpenChat;
    action->attr_list.attributes[0].id = AttributeIdTitle;
    action->attr_list.attributes[0].cstring = (char *)pbl_i18n_get("Open chat", __FILE__);
    action++;
  }
  if (positive_action) {
    *buffer = prv_fill_native_ancs_action(buffer, action, PBL_BT_ANCS_ACTION_POSITIVE,
                                          positive_action, app_id, is_voice_mail);
    action++;
  }
  if (negative_action) {
    *buffer = prv_fill_native_ancs_action(buffer, action, PBL_BT_ANCS_ACTION_NEGATIVE,
                                          negative_action, app_id, is_voice_mail);
    action++;
  }
  if (pebble_actions) {
    for (int i = 0; i < pebble_actions->num_actions; i++) {
      TimelineItemAction *pbl_action = &pebble_actions->actions[i];
      if (prv_should_hide_reply_because_group_sms(pbl_action, app_id, subtitle)) {
        continue;
      }

      *buffer = prv_fill_pebble_ancs_action(buffer, buf_end, action, pbl_action);
      action++;
    }
  }
}

TimelineItem *ancs_item_create_and_populate(const struct pbl_bt_ancs_attr *const *notif_attributes,
                                            const struct pbl_bt_ancs_attr *const *app_attributes,
                                            const ANCSAppMetadata *app_metadata,
                                            iOSNotifPrefs *notif_prefs, time_t timestamp,
                                            const struct pbl_bt_ancs_notif *notif) {
  const struct pbl_bt_ancs_attr *app_id = notif_attributes[ANCS_NOTIF_ATTR_APP_ID];
  const struct pbl_bt_ancs_attr *display_name = app_attributes[ANCS_APP_ATTR_DISPLAY_NAME];
  const struct pbl_bt_ancs_attr *title = notif_attributes[ANCS_NOTIF_ATTR_TITLE];
  const bool has_multimedia =
      (ancs_notifications_util_is_sms(app_id) && (notif->flags & PBL_BT_ANCS_FLAG_MULTIMEDIA));

  if (display_name) {
    // dedupe title & display name, they often are the same
    if (ancs_attr_equal(display_name, title)) {
      title = nullptr;
    }

    // The banner title shows the display name, so it is kept on displays that have one
#if !NOTIFICATION_LAYOUT_BANNER_TITLE
    // Hide display name if we have custom app metadata for this app.
    // If the app_metadata, not not have a name, then we have the generic app metadata.
    if (app_metadata->app_id) {
      display_name = nullptr;
    }
#endif
  }

  const struct pbl_bt_ancs_attr *subtitle = notif_attributes[ANCS_NOTIF_ATTR_SUBTITLE];
  const struct pbl_bt_ancs_attr *message = notif_attributes[ANCS_NOTIF_ATTR_MESSAGE];

  // Action labels (optional)
  const struct pbl_bt_ancs_attr *positive_action =
      notif_attributes[ANCS_NOTIF_ATTR_POSITIVE_ACTION_LABEL];
  if (positive_action && positive_action->len == 0) {
    positive_action = nullptr;
  }
  const struct pbl_bt_ancs_attr *negative_action =
      notif_attributes[ANCS_NOTIF_ATTR_NEGATIVE_ACTION_LABEL];
  if (negative_action && negative_action->len == 0) {
    negative_action = nullptr;
  }

  // See if we support any additional actions (beyond what ANCS supports) for this type of notif
  if (app_id && app_id->len == 0) {
    app_id = nullptr;
  }

  // At this point we know that the attributes we have extracted are valid and the sizes thereof
  // can be trusted (no error from ancs_util_attr_ptrs). If the length of any of the strings is the
  // max allowed by ANCS, assume that the message has been truncated and add an ellipsis to the
  // string

  size_t required_space_for_strings = 0;

  required_space_for_strings += prv_max_ellipsified_cstring_size(title);
  required_space_for_strings += prv_max_ellipsified_cstring_size(display_name);
  required_space_for_strings += prv_max_ellipsified_cstring_size(subtitle);
  if (has_multimedia) {
    required_space_for_strings += MULTIMEDIA_INDICATOR_LENGTH;
  }
  required_space_for_strings += prv_max_ellipsified_cstring_size(message);
  required_space_for_strings += prv_max_ellipsified_cstring_size(positive_action);
  required_space_for_strings += prv_max_ellipsified_cstring_size(negative_action);
  required_space_for_strings += prv_max_ellipsified_cstring_size(app_id);

  if (prv_should_add_sender_attr(app_id, title)) {
    required_space_for_strings += prv_max_ellipsified_cstring_size(title);
  }

  if (notif_prefs) {
    const Attribute *vibe = attribute_find(&notif_prefs->attr_list, AttributeIdVibrationPattern);
    if (vibe) {
      required_space_for_strings += Uint32ListSize(vibe->uint32_list->num_values);
    }
  }

  int num_pebble_actions = 0;
  if (notif_prefs) {
    for (int i = 0; i < notif_prefs->action_group.num_actions; i++) {
      TimelineItemAction *action = &notif_prefs->action_group.actions[i];
      if (prv_should_hide_reply_because_group_sms(action, app_id, subtitle)) {
        continue;
      }
      required_space_for_strings += attribute_list_get_buffer_size(&action->attr_list);
      num_pebble_actions++;
    }
  }

  const int max_num_actions = 8; // Arbitrarily chosen
  int num_native_actions = (positive_action ? 1 : 0) + (negative_action ? 1 : 0);
  // Only when there's room: it must not push the phone's actions past max_num_actions
  const bool open_chat = ancs_attr_equal_cstring(app_id, IOS_BEEPER_APP_ID) &&
                         num_native_actions + num_pebble_actions < max_num_actions;
  int num_actions = (open_chat ? 1 : 0) + num_native_actions + num_pebble_actions;

  uint8_t attributes_per_action[max_num_actions];
  int action_idx = 0;

  // Order of actions: Open chat, ANCS positive, ANCS negative, Custom Pebble Actions
  // The order the actions get populated in prv_populate_actions must be the same
  if (open_chat) {
    attributes_per_action[action_idx++] = 1; // title, a static i18n string
  }
  if (positive_action) {
    attributes_per_action[action_idx++] = NUM_NATIVE_ANCS_ACTION_ATTRS;
  }
  if (negative_action) {
    attributes_per_action[action_idx++] = NUM_NATIVE_ANCS_ACTION_ATTRS;
  }
  if (notif_prefs) {
    for (int i = 0; i < notif_prefs->action_group.num_actions; i++) {
      TimelineItemAction *action = &notif_prefs->action_group.actions[i];
      if (prv_should_hide_reply_because_group_sms(action, app_id, subtitle)) {
        continue;
      }

      attributes_per_action[action_idx++] = action->attr_list.num_attributes;
    }
  }

  int num_attr = ((title && title->len > 0 && !has_multimedia) ? 1 : 0) +
                 ((display_name && display_name->len > 0) ? 1 : 0) + ((subtitle->len > 0) ? 1 : 0) +
                 ((app_id->len > 0) ? 1 : 0) + ((message->len > 0 || has_multimedia) ? 1 : 0) +
                 (prv_should_add_sender_attr(app_id, title) ? 1 : 0) + 1; // for icon

#if PBL_COLOR
  bool has_bg_color = (app_metadata->app_color != 0);
  bool has_primary_color = false;
  if (notif_prefs) {
    if (attribute_find(&notif_prefs->attr_list, AttributeIdBgColor)) {
      has_bg_color = true;
    }
    if (attribute_find(&notif_prefs->attr_list, AttributeIdPrimaryColor)) {
      has_primary_color = true;
    }
  }
  if (has_bg_color)
    num_attr++;
  if (has_primary_color)
    num_attr++;
#else
#endif

  if (notif_prefs && attribute_find(&notif_prefs->attr_list, AttributeIdVibrationPattern)) {
    num_attr++;
  }

  uint8_t *buffer;
  TimelineItem *item = timeline_item_create(num_attr, num_actions, attributes_per_action,
                                            required_space_for_strings, &buffer);

  if (!item) {
    // Don't panic on out of memory for notifications
    PBL_LOG_WRN("Ignoring ANCS notification (out of memory)");
    return nullptr;
  }

  item->header.timestamp = timestamp;

  prv_populate_attributes(item, &buffer, title, display_name, subtitle, message, app_id,
                          app_metadata, notif_prefs, has_multimedia);

  uint8_t *buf_end = buffer + required_space_for_strings;
  prv_populate_actions(item, &buffer, buf_end, positive_action, negative_action, subtitle, app_id,
                       notif_prefs ? &notif_prefs->action_group : nullptr,
                       notif->category == PBL_BT_ANCS_CATEGORY_VOICEMAIL);

  return item;
}

// Replace the dismiss action of a timeline item with the ancs negative action
void ancs_item_update_dismiss_action(TimelineItem *item, uint32_t uid,
                                     const struct pbl_bt_ancs_attr *attr_action_neg) {
  TimelineItemAction *dismiss = timeline_item_find_dismiss_action(item);

  if (dismiss) {
    attribute_list_init_list(NUM_NATIVE_ANCS_ACTION_ATTRS + 1, &dismiss->attr_list);

    uint8_t *string_buffer = nullptr;
    prv_fill_native_ancs_action(&string_buffer, dismiss, PBL_BT_ANCS_ACTION_NEGATIVE,
                                attr_action_neg, nullptr, false);

    // Add ancs ID as attribute since reminder's parent needs to be the associated pin
    dismiss->attr_list.attributes[NUM_NATIVE_ANCS_ACTION_ATTRS].id = AttributeIdAncsId;
    dismiss->attr_list.attributes[NUM_NATIVE_ANCS_ACTION_ATTRS].uint32 = uid;

    // Copy the timeline item to move the new action back into the single buffer
    TimelineItem *new_item = timeline_item_copy(item);

    pbl_free(string_buffer);
    attribute_list_destroy_list(&dismiss->attr_list);

    timeline_item_free_allocated_buffer(item);
    *item = *new_item;
    new_item->allocated_buffer = nullptr;
    timeline_item_destroy(new_item);
  }
}
