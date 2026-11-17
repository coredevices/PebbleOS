/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/timeline/item.h>

void PBL_WEAK timeline_item_destroy(TimelineItem *item) {
}

void PBL_WEAK timeline_item_free_allocated_buffer(TimelineItem *item) {
}

TimelineItem *PBL_WEAK timeline_item_create_with_attributes(time_t timestamp, uint16_t duration,
                                                            TimelineItemType type, LayoutId layout,
                                                            AttributeList *attr_list,
                                                            TimelineItemActionGroup *action_group) {
  return nullptr;
}

bool PBL_WEAK timeline_item_action_is_ancs(const TimelineItemAction *action) {
  return false;
}

bool PBL_WEAK timeline_item_action_is_dismiss(const TimelineItemAction *action) {
  return false;
}

TimelineItemAction *PBL_WEAK timeline_item_find_dismiss_action(const TimelineItem *item) {
  return nullptr;
}

bool PBL_WEAK timeline_item_is_ancs_notif(const TimelineItem *item) {
  return false;
}

uint8_t *PBL_WEAK timeline_item_serialized_widen(const uint8_t *val, size_t val_len,
                                                 size_t *out_len) {
  return nullptr;
}

size_t PBL_WEAK timeline_item_serialized_narrow(uint8_t *val, size_t val_len) {
  return val_len;
}
