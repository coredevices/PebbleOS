/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/dialogs/expandable_dialog.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/graphics/ui/window_stack_private.h>

PBL_WEAK ExpandableDialog *expandable_dialog_create(const char *dialog_name) {
  return nullptr;
}

PBL_WEAK ExpandableDialog *expandable_dialog_create_with_params(
    const char *dialog_name, uint32_t icon, const char *text, GColor text_color,
    GColor background_color, DialogCallbacks *callbacks, uint32_t select_icon,
    ClickHandler select_click_handler) {
  return nullptr;
}

PBL_WEAK Dialog *expandable_dialog_get_dialog(ExpandableDialog *expandable_dialog) {
  if (expandable_dialog == nullptr) {
    return nullptr;
  }
  return &expandable_dialog->dialog;
}

PBL_WEAK void expandable_dialog_push(ExpandableDialog *expandable_dialog,
                                     WindowStack *window_stack) {
  return;
}

PBL_WEAK void app_expandable_dialog_push(ExpandableDialog *expandable_dialog) {
}

PBL_WEAK void expandable_dialog_pop(ExpandableDialog *expandable_dialog) {
  return;
}

PBL_WEAK void expandable_dialog_set_select_action(ExpandableDialog *expandable_dialog,
                                                  uint32_t resource_id,
                                                  ClickHandler select_click_handler) {
  return;
}

PBL_WEAK void expandable_dialog_close_cb(ClickRecognizerRef recognizer, void *e_dialog) {
  return;
}

PBL_WEAK void expandable_dialog_show_action_bar(ExpandableDialog *expandable_dialog,
                                                bool show_action_bar) {
  return;
}
