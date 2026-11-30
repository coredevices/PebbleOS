/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "transcription_dialog.h"

#include <pbl/kernel/assert.h>

#include <applib/applib_malloc.auto.h>
#include <applib/graphics/gtypes.h>
#include <applib/ui/action_bar_layer.h>
#include <kernel/ui/kernel_ui.h>
#include <resource/resource_ids.auto.h>
#include <shell/system_theme.h>

#define POP_WINDOW_DELAY (400)

static void prv_transcription_dialog_unload(void *context) {
  TranscriptionDialog *transcription_dialog = context;
  if (transcription_dialog->pop_timer) {
    app_timer_cancel(transcription_dialog->pop_timer);
    transcription_dialog->pop_timer = nullptr;
  }
}

static void prv_transcription_dialog_select_cb(void *context) {
  TranscriptionDialog *transcription_dialog = context;
  transcription_dialog->pop_timer = nullptr;
  if (transcription_dialog->keep_alive_on_select) {
    action_bar_layer_clear_icon(&transcription_dialog->e_dialog.action_bar, BUTTON_ID_SELECT);
  } else {
    transcription_dialog_pop(transcription_dialog);
  }
}

static void prv_transcription_dialog_select_handler(ClickRecognizerRef recognizer, void *context) {
  TranscriptionDialog *transcription_dialog = context;
  if (transcription_dialog->select_pressed) {
    // We are waiting to pop the window, don't run the callback again
    return;
  }
  transcription_dialog->select_pressed = true;

  if (transcription_dialog->callback) {
    if (transcription_dialog->callback_context) {
      transcription_dialog->callback(transcription_dialog->callback_context);
    } else {
      transcription_dialog->callback(transcription_dialog);
    }
  }

  transcription_dialog->pop_timer = app_timer_register(
      POP_WINDOW_DELAY, prv_transcription_dialog_select_cb, transcription_dialog);
}

void transcription_dialog_update_text(TranscriptionDialog *transcription_dialog, char *buffer,
                                      uint16_t buffer_len) {
  (void)buffer_len;
  Dialog *dialog = expandable_dialog_get_dialog((ExpandableDialog *)transcription_dialog);
  dialog_set_text_buffer(dialog, buffer, false /* take_ownership */);
}

void transcription_dialog_push(TranscriptionDialog *transcription_dialog,
                               WindowStack *window_stack) {
  PBL_ASSERTN(transcription_dialog);
  expandable_dialog_push((ExpandableDialog *)transcription_dialog, window_stack);
}

void app_transcription_dialog_push(TranscriptionDialog *transcription_dialog) {
  PBL_ASSERTN(transcription_dialog);
  app_expandable_dialog_push((ExpandableDialog *)transcription_dialog);
}

void transcription_dialog_pop(TranscriptionDialog *transcription_dialog) {
  PBL_ASSERTN(transcription_dialog);
  expandable_dialog_pop((ExpandableDialog *)transcription_dialog);
}

void transcription_dialog_set_callback(TranscriptionDialog *transcription_dialog,
                                       TranscriptionConfirmationCallback callback,
                                       void *callback_context) {
  PBL_ASSERTN(transcription_dialog);
  transcription_dialog->callback = callback;
  transcription_dialog->callback_context = callback_context;
}

void transcription_dialog_keep_alive_on_select(TranscriptionDialog *transcription_dialog,
                                               bool keep_alive_on_select) {
  PBL_ASSERTN(transcription_dialog);
  transcription_dialog->keep_alive_on_select = keep_alive_on_select;
}

TranscriptionDialog *transcription_dialog_create(void) {
  TranscriptionDialog *transcription_dialog = applib_type_malloc(TranscriptionDialog);
  if (!transcription_dialog) {
    return nullptr;
  }

  transcription_dialog_init(transcription_dialog);
  return transcription_dialog;
}

void transcription_dialog_init(TranscriptionDialog *transcription_dialog) {
  *transcription_dialog = (TranscriptionDialog){};

  expandable_dialog_init((ExpandableDialog *)transcription_dialog, "Transcription Dialog");
  expandable_dialog_set_body_font((ExpandableDialog *)transcription_dialog,
                                  system_theme_get_font(TextStyleFont_Body));
  expandable_dialog_set_select_action((ExpandableDialog *)transcription_dialog,
                                      RESOURCE_ID_ACTION_BAR_ICON_CHECK,
                                      prv_transcription_dialog_select_handler);

  Dialog *dialog = expandable_dialog_get_dialog((ExpandableDialog *)transcription_dialog);
  dialog_set_callbacks(dialog,
                       &(DialogCallbacks){
                         .unload = prv_transcription_dialog_unload,
                       },
                       transcription_dialog);
  dialog_show_status_bar_layer(dialog, true /* show status bar */);
  dialog_set_timeout(dialog, DIALOG_TIMEOUT_INFINITE);

  status_bar_layer_set_colors(&dialog->status_layer, GColorLightGray, GColorBlack);
}
