/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/notifications/notification_conversation.h>

PBL_WEAK NotificationConversation *notification_conversation_create(const TimelineItem *newest) {
  return nullptr;
}
