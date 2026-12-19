/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/notifications/accessory_notifications.h>

PBL_WEAK void accessory_notifications_init(void) {
}

PBL_WEAK bool accessory_notifications_invoke_action(const TimelineItem *item,
                                                    const TimelineItemAction *action,
                                                    const AttributeList *reply_attributes) {
  return false;
}
