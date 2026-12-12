/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/logging/logging.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscall/syscall.h>
#include <pebble/ui/dialogs/bt_conn_dialog.h>
#include <pebble/ui/dialogs/dialog.h>
#include <pebble/ui/dialogs/private.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

static void prv_handle_comm_session_event(void *data, void *context) {
  BtConnDialog *bt_dialog = context;
  const PebbleCommSessionEvent event = comm_session_event_unpack(data);
  if (!event.is_system) {
    return;
  }

  if (event.is_open) {
    if (bt_dialog->connected_handler) {
      bt_dialog->connected_handler(true, bt_dialog->context);
    }
    // handler to NULL so it won't be called again during the unload
    bt_dialog->connected_handler = nullptr;
    dialog_pop(&bt_dialog->dialog.dialog);
  }
}

static void prv_bt_dialog_unload(void *context) {
  BtConnDialog *bt_dialog = context;
  pbl_wire_unsubscribe(&bt_dialog->pebble_app_subscriber);
  if (bt_dialog->connected_handler) {
    bt_dialog->connected_handler(false, bt_dialog->context);
  }
  if (bt_dialog->owns_buffer) {
    applib_free(bt_dialog->text_buffer);
  }
}

void bt_conn_dialog_push(BtConnDialog *bt_dialog, BtConnDialogResultHandler handler,
                         void *context) {
  if (!bt_dialog) {
    bt_dialog = bt_conn_dialog_create();
    if (!bt_dialog) {
      return;
    }
  }
  bt_dialog->connected_handler = handler;
  bt_dialog->context = context;

  pbl_wire_unsubscribe(&bt_dialog->pebble_app_subscriber);
  bt_dialog->pebble_app_subscriber = (struct pbl_wire_subscriber){
    .chan = &comm_session_chan,
    .fn = prv_handle_comm_session_event,
    .context = bt_dialog,
  };
  pbl_wire_subscribe(&bt_dialog->pebble_app_subscriber);

  WindowStack *window_stack = nullptr;
  if (pebble_task_get_current() == PebbleTask_App) {
    window_stack = app_state_get_window_stack();
  } else {
    // Bluetooth disconnection events are always displayed at maximum priority.
    window_stack = modal_manager_get_window_stack(ModalPriorityCritical);
  }
  simple_dialog_push(&bt_dialog->dialog, window_stack);
}

BtConnDialog *bt_conn_dialog_create(void) {
  BtConnDialog *bt_dialog = applib_malloc(sizeof(BtConnDialog));
  if (!bt_dialog) {
    return nullptr;
  }
  bt_conn_dialog_init(bt_dialog, nullptr, 0);
  return bt_dialog;
}

void bt_conn_dialog_init(BtConnDialog *bt_dialog, char *text_buffer, size_t buffer_size) {
  memset(bt_dialog, 0, sizeof(BtConnDialog));

  simple_dialog_init(&bt_dialog->dialog, "Bluetooth Disconnected");
  Dialog *dialog = &bt_dialog->dialog.dialog;

  size_t len = sys_i18n_get_length("Check bluetooth connection");
  if (text_buffer) {
    if (len >= buffer_size) {
      PBL_LOG_WRN("Bluetooth dialog text truncated: %zu bytes", len);
    }
    bt_dialog->text_buffer = text_buffer;
    bt_dialog->owns_buffer = false;
  } else {
    buffer_size = len + 1;
    bt_dialog->text_buffer = applib_malloc(buffer_size);
    bt_dialog->owns_buffer = (bt_dialog->text_buffer != nullptr);
  }

  if (bt_dialog->text_buffer) {
    sys_i18n_get_with_buffer("Check bluetooth connection", bt_dialog->text_buffer, buffer_size);
    dialog_set_text(dialog, bt_dialog->text_buffer);
  }
  dialog_set_icon(dialog, RESOURCE_ID_WATCH_DISCONNECTED_LARGE);
  dialog_show_status_bar_layer(dialog, true);
  dialog_set_callbacks(dialog, &(DialogCallbacks){.unload = prv_bt_dialog_unload}, bt_dialog);
}
