/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/dialogs/simple_dialog.h>
#include <pebble/graphics/ui/preferred_durations.h>
#include <pebble/shell/normal/language_ui.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

static void prv_push_language_changed_dialog(void *data) {
  const char *lang_name = (const char *)data;
  SimpleDialog *simple_dialog = simple_dialog_create("LangFileChanged");
  Dialog *dialog = simple_dialog_get_dialog(simple_dialog);
  dialog_set_text(dialog, lang_name);
  dialog_set_icon(dialog, RESOURCE_ID_GENERIC_CONFIRMATION_LARGE);
  dialog_set_background_color(dialog, GColorJaegerGreen);
  dialog_set_timeout(dialog, preferred_result_display_duration());
  simple_dialog_push(simple_dialog, modal_manager_get_window_stack(ModalPriorityAlert));
  // after dialog closes, launch the watchface
  watchface_launch_default(nullptr);
}

void language_ui_display_changed(const char *lang_name) {
  launcher_task_add_callback(prv_push_language_changed_dialog, (void *)lang_name);
}
