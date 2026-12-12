/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/malloc.h>

#include <pebble/applib/ui/dialogs/expandable_dialog.h>
#include <pebble/core/event_loop.h>
#include <pebble/popups/health_tracking_ui.h>
#include <pebble/services/light.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

typedef struct HealthTrackingUIData {
  uint32_t res_id;
  const char *text;
  bool show_action_bar;
} HealthTrackingUIData;

// ---------------------------------------------------------------------------
static WindowStack *prv_get_window_stack(void) {
  return modal_manager_get_window_stack(ModalPriorityAlert);
}

// ---------------------------------------------------------------------------
static void prv_select_handler(ClickRecognizerRef recognizer, void *context) {
  ExpandableDialog *expandable_dialog = context;
  expandable_dialog_pop(expandable_dialog);
}

// ---------------------------------------------------------------------------
static void prv_push_enable_in_mobile_dialog(void *context) {
  HealthTrackingUIData *data = context;
  ExpandableDialog *expandable_dialog = expandable_dialog_create("Health Disabled");
  Dialog *dialog = expandable_dialog_get_dialog(expandable_dialog);

  // Set the base dialog properties
  dialog_set_text(dialog, pbl_i18n_get(data->text, dialog));
  // pbl_i18n_free(data->text, dialog);
  dialog_set_icon(dialog, data->res_id);
  dialog_set_vibe(dialog, false);

  // Set the expandable dialog properties
  expandable_dialog_show_action_bar(expandable_dialog, data->show_action_bar);
  if (data->show_action_bar) {
    expandable_dialog_set_select_action(expandable_dialog, RESOURCE_ID_ACTION_BAR_ICON_CHECK,
                                        prv_select_handler);
  }

  expandable_dialog_push(expandable_dialog, prv_get_window_stack());

  light_enable_interaction();

  pbl_free(data);
}

// ---------------------------------------------------------------------------
void health_tracking_ui_show_message(uint32_t res_id, const char *text, bool show_action_bar) {
  HealthTrackingUIData *data = pbl_malloc(sizeof(HealthTrackingUIData));
  *data = (HealthTrackingUIData){
    .res_id = res_id,
    .text = text,
    .show_action_bar = show_action_bar,
  };

  launcher_task_add_callback(prv_push_enable_in_mobile_dialog, data);
}

// ---------------------------------------------------------------------------
void health_tracking_ui_feature_show_disabled(void) {
  /// Feature requires health dialog
  static const char *msg = pbl_i18n_noop(
      "This feature requires Pebble Health to work. Enable Health in the Pebble"
      " mobile app to continue.");

  health_tracking_ui_show_message(RESOURCE_ID_GENERIC_WARNING_TINY, msg, false);
}
