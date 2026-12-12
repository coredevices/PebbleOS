/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/timeline/item.h>
#include <pebble/services/timeline/timeline_actions.h>

void PBL_WEAK timeline_actions_add_action_to_root_level(TimelineItemAction *action,
                                                        ActionMenuLevel *root_level) {
}

ActionMenuLevel *PBL_WEAK timeline_actions_create_action_menu_root_level(
    uint8_t num_actions, uint8_t separator_index, TimelineItemActionSource source) {
  return nullptr;
}

PBL_WEAK ActionMenu *timeline_actions_push_action_menu(ActionMenuConfig *base_config,
                                                       WindowStack *window_stack) {
  return nullptr;
}

ActionMenu *PBL_WEAK timeline_actions_push_response_menu(
    TimelineItem *item, TimelineItemAction *reply_action, GColor bg_color,
    ActionMenuDidCloseCb did_close_cb, WindowStack *window_stack, TimelineItemActionSource source,
    bool standalone_reply) {
  return nullptr;
}

void PBL_WEAK timeline_actions_cleanup_action_menu(ActionMenu *action_menu,
                                                   const ActionMenuItem *item, void *context) {
}

void PBL_WEAK timeline_actions_dismiss_all(NotificationInfo *notif_list, int num_notifications,
                                           ActionMenu *action_menu,
                                           ActionCompleteCallback dismiss_all_complete_callback,
                                           void *dismiss_all_cb_data) {
}

void PBL_WEAK timeline_actions_invoke_action(const TimelineItemAction *action,
                                             const TimelineItem *pin, ActionCompleteCallback cb,
                                             void *cb_data) {
}
