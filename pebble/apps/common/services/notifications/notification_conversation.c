/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/uuid.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/notifications/notification_conversation.h>
#include <pebble/services/notifications/notification_storage.h>

#define KEY_SIZE NOTIFICATION_CONVERSATION_KEY_SIZE

static const char *prv_string(const AttributeList *attrs, AttributeId id) {
  const char *str = attribute_get_string(attrs, id, "");
  return PBL_IS_EMPTY_STRING(str) ? nullptr : str;
}

//! Person in Android's "<conversation>: <person>" group title, or NULL.
static const char *prv_android_group_sender(const char *title, const char *conversation) {
  const size_t len = strlen(conversation);
  if (!title || (strncmp(title, conversation, len) != 0) || (strncmp(title + len, ": ", 2) != 0)) {
    return nullptr;
  }
  const char *person = string_strip_leading_whitespace(title + len + 2);
  return PBL_IS_EMPTY_STRING(person) ? nullptr : person;
}

const char *notification_conversation_key(const TimelineItem *item, char *buffer,
                                          size_t buffer_size, const char **sender_out) {
  const AttributeList *attrs = &item->attr_list;
  const char *sender = prv_string(attrs, AttributeIdSender);
  const char *title = prv_string(attrs, AttributeIdTitle);
  const char *group_sender = nullptr;
  if (sender_out) {
    *sender_out = nullptr;
  }
  // Only messaging notifications carry a Sender
  if (!sender || (buffer_size == 0)) {
    return nullptr;
  }
  if (timeline_item_is_ancs_notif(item)) {
    const char *app = attribute_get_string(attrs, AttributeIdiOSAppIdentifier, "");
    // Calls carry a Sender too, but aren't messages
    if (strcmp(app, IOS_PHONE_KEY) == 0) {
      return nullptr;
    }
    const char *group = prv_string(attrs, AttributeIdSubtitle);
    snprintf(buffer, buffer_size, "%s|%c|%s", app, group ? 'g' : 'p', group ?: (title ?: sender));
    group_sender = group ? title : nullptr;
  } else {
    strncpy(buffer, sender, buffer_size - 1);
    buffer[buffer_size - 1] = '\0';
    string_strip_trailing_whitespace(buffer, buffer);
    const char *start = string_strip_leading_whitespace(buffer);
    if (PBL_IS_EMPTY_STRING(start)) {
      return nullptr;
    }
    memmove(buffer, start, strlen(start) + 1);
    group_sender = prv_android_group_sender(title, buffer);
  }
  if (sender_out) {
    *sender_out = group_sender;
  }
  return buffer;
}

void notification_conversation_add(NotificationConversation *conversation, const Uuid *id,
                                   time_t timestamp, const char *sender, const char *body) {
  NotificationConversationMessage *msgs = conversation->earlier;
  int count = conversation->num_earlier;
  // Insertion point keeps the messages oldest first
  int pos = count;
  while ((pos > 0) && (msgs[pos - 1].timestamp > timestamp)) {
    pos--;
  }
  if (count == NOTIFICATION_CONVERSATION_MAX_EARLIER) {
    if (pos == 0) {
      return; // older than every message kept
    }
    // Drop the oldest
    memmove(&msgs[0], &msgs[1], (pos - 1) * sizeof(msgs[0]));
    pos--;
  } else {
    memmove(&msgs[pos + 1], &msgs[pos], (count - pos) * sizeof(msgs[0]));
    conversation->num_earlier++;
  }
  NotificationConversationMessage *msg = &msgs[pos];
  *msg = (NotificationConversationMessage){.id = *id, .timestamp = timestamp};
  strncpy(msg->sender, sender ?: "", sizeof(msg->sender) - 1);
  strncpy(msg->body, body, sizeof(msg->body) - 1);
  if (strlen(body) > sizeof(msg->body) - 1) {
    // Cut off: end on a whole character, then an ellipsis
    size_t end = sizeof(msg->body) - 4;
    while ((end > 0) && (((uint8_t)msg->body[end] & 0xC0) == 0x80)) {
      end--;
    }
    memcpy(&msg->body[end], "\xE2\x80\xA6", 4);
  }
}

typedef struct {
  const CommonTimelineItemHeader *newest;
  const char *key;
  NotificationConversation *conversation;
  //! Storage is in arrival order: a message of the same second after the newest came later.
  bool newest_seen;
} GatherContext;

static bool prv_gather_callback(void *data, const CommonTimelineItemHeader *header,
                                const TimelineItem *item) {
  GatherContext *ctx = data;
  if (uuid_equal(&header->id, &ctx->newest->id)) {
    ctx->newest_seen = true;
    return true;
  }
  if (!item || (header->timestamp > ctx->newest->timestamp) ||
      ((header->timestamp == ctx->newest->timestamp) && ctx->newest_seen)) {
    return true;
  }
  char key[KEY_SIZE];
  const char *sender;
  const char *body = prv_string(&item->attr_list, AttributeIdBody);
  if (body && notification_conversation_key(item, key, sizeof(key), &sender) &&
      (strcmp(key, ctx->key) == 0)) {
    notification_conversation_add(ctx->conversation, &header->id, header->timestamp, sender, body);
  }
  return true;
}

const char *notification_conversation_name(const TimelineItem *item) {
  const AttributeList *attrs = &item->attr_list;
  return timeline_item_is_ancs_notif(item)
             ? (prv_string(attrs, AttributeIdSubtitle) ?: prv_string(attrs, AttributeIdTitle) ?:
                prv_string(attrs, AttributeIdSender))
             : prv_string(attrs, AttributeIdSender);
}

NotificationConversation *notification_conversation_create(const TimelineItem *newest) {
  char key[KEY_SIZE];
  const char *newest_sender;
  if (!notification_conversation_key(newest, key, sizeof(key), &newest_sender)) {
    return nullptr;
  }
  NotificationConversation *conversation = applib_zalloc(sizeof(*conversation));
  // Off the stack: the caller is already deep in layout code. A byte over the kept size tells a
  // body that fits from one that was cut.
  char (*strings)[NOTIFICATION_CONVERSATION_TEXT_SIZE + 1] =
      applib_malloc(5 * (NOTIFICATION_CONVERSATION_TEXT_SIZE + 1));
  if (!conversation || !strings) {
    applib_free(conversation);
    applib_free(strings);
    return nullptr;
  }
  Attribute attributes[] = {
    {.id = AttributeIdSender, .cstring = strings[0]},
    {.id = AttributeIdTitle, .cstring = strings[1]},
    {.id = AttributeIdSubtitle, .cstring = strings[2]},
    {.id = AttributeIdBody, .cstring = strings[3]},
    {.id = AttributeIdiOSAppIdentifier, .cstring = strings[4]},
  };
  AttributeList attr_list = {
    .num_attributes = PBL_ARRAY_SIZE(attributes),
    .attributes = attributes,
  };
  GatherContext ctx = {.newest = &newest->header, .key = key, .conversation = conversation};
  notification_storage_iterate_strings_after(
      newest->header.timestamp - NOTIFICATION_CONVERSATION_WINDOW_S, &attr_list,
      NOTIFICATION_CONVERSATION_TEXT_SIZE + 1, prv_gather_callback, &ctx);
  applib_free(strings);
  if (conversation->num_earlier == 0) {
    applib_free(conversation);
    return nullptr;
  }
  const char *name = notification_conversation_name(newest);
  strncpy(conversation->name, name ?: "", sizeof(conversation->name) - 1);
  strncpy(conversation->newest_sender, newest_sender ?: "",
          sizeof(conversation->newest_sender) - 1);
  return conversation;
}
