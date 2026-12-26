/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/**
 * @file notification_conversation.h
 * @brief Earlier messages of a notification's conversation, shown on the same card.
 *
 * A messaging notification's conversation is its app and chat: the Android Sender (the
 * conversation title, or the person in a one-to-one chat), or on iOS the app plus the group
 * (Subtitle) or the person (Title). Its earlier messages are the stored notifications of that
 * conversation from the few minutes before it.
 * @{
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include <pbl/util/string.h>
#include <pbl/util/uuid.h>

#include <pebble/services/notifications/ancs/ancs_notifications.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/item.h>

/** @brief Room for a conversation key: "<app>|g|<group>" or "<app>|p|<person>" with ANCS's
 * longest values. */
#define NOTIFICATION_CONVERSATION_KEY_SIZE (ANCS_APP_ID_MAX_LENGTH + ANCS_TITLE_MAX_LENGTH + 8)

/** @brief How far back earlier messages are gathered. */
#define NOTIFICATION_CONVERSATION_WINDOW_S (10 * 60)
/** @brief Most earlier messages kept; with the newest that makes five. */
#define NOTIFICATION_CONVERSATION_MAX_EARLIER 4
/** @brief Longest text kept of an earlier message, including the terminator. */
#define NOTIFICATION_CONVERSATION_TEXT_SIZE 200

/** @brief One earlier message. */
typedef struct {
  /** Its notification. */
  Uuid id;
  /** When it arrived. */
  time_t timestamp;
  /** Who sent it in a group chat, empty otherwise. */
  char sender[ATTRIBUTE_TITLE_MAX_LEN + 1];
  /** Its text. */
  char body[NOTIFICATION_CONVERSATION_TEXT_SIZE];
} NotificationConversationMessage;

/** @brief Earlier messages of a conversation. */
typedef struct {
  /** Name of the conversation: the group, or the person in a one-to-one chat. */
  char name[ATTRIBUTE_TITLE_MAX_LEN + 1];
  /** Who sent the newest message in a group chat, empty otherwise. */
  char newest_sender[ATTRIBUTE_TITLE_MAX_LEN + 1];
  /** Number of earlier messages. */
  uint8_t num_earlier;
  /** Earlier messages, oldest first. */
  NotificationConversationMessage earlier[NOTIFICATION_CONVERSATION_MAX_EARLIER];
} NotificationConversation;

/**
 * @brief The person in Android's title for a group message: "<conversation>: <person>" or
 * "<conversation> (N messages): <person>".
 *
 * @param title The notification's title, or NULL.
 * @param conversation Name of the conversation, or NULL.
 * @return The person, in @p title, or NULL when it isn't such a title.
 */
static inline const char *notification_android_group_sender(const char *title,
                                                            const char *conversation) {
  const size_t len = conversation ? strlen(conversation) : 0;
  if (!title || !conversation || (strncmp(title, conversation, len) != 0)) {
    return nullptr;
  }
  const char *rest = title + len;
  if (strncmp(rest, ": ", 2) == 0) {
    rest += 2;
  } else if (strncmp(rest, " : ", 3) == 0) {
    rest += 3;
  } else if (strncmp(rest, " (", 2) == 0) {
    const char *sep = strstr(rest + 2, "): ");
    if (!sep) {
      return nullptr;
    }
    rest = sep + 3;
  } else {
    return nullptr;
  }
  rest = string_strip_leading_whitespace(rest);
  return PBL_IS_EMPTY_STRING(rest) ? nullptr : rest;
}

/**
 * @brief Conversation of a notification.
 *
 * @param item Notification; only its header and string attributes are read.
 * @param buffer Where the key is built.
 * @param buffer_size Size of @p buffer.
 * @param[out] sender_out If not NULL, set to the person who sent it in a group chat, or NULL.
 * @return The key in @p buffer, or NULL when the notification isn't a message.
 */
const char *notification_conversation_key(const TimelineItem *item, char *buffer,
                                          size_t buffer_size, const char **sender_out);

/**
 * @brief Name of a notification's conversation: the group, or the person in a one-to-one chat.
 *
 * @param item Notification with a conversation key.
 * @return The name, from @p item's attributes, or NULL when it has none.
 */
const char *notification_conversation_name(const TimelineItem *item);

/**
 * @brief Gathers the earlier messages of a notification's conversation from storage.
 *
 * @param newest The notification shown.
 * @return The earlier messages, allocated with applib_malloc, or NULL when there are none.
 */
NotificationConversation *notification_conversation_create(const TimelineItem *newest);

/**
 * @brief Adds a stored message to a conversation being gathered, keeping the newest ones in order.
 *
 * Exposed for unit tests.
 *
 * @param conversation Conversation being gathered.
 * @param id Its notification.
 * @param timestamp When the message arrived.
 * @param sender Group sender or NULL.
 * @param body Message text.
 */
void notification_conversation_add(NotificationConversation *conversation, const Uuid *id,
                                   time_t timestamp, const char *sender, const char *body);

/** @} */
