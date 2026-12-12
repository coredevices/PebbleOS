/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "../prf_qr.h"
#include "getting_started_button_combo.h"

#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/gap.h>
#include <pbl/pp/session.h>
#include <pbl/version.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/apps/core/spinner_ui_window.h>
#include <pebble/apps/prf/recovery_first_use/recovery_first_use.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/mfg/mfg_info.h>
#include <pebble/mfg/mfg_serials.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/services/bluetooth/local_id.h>
#include <pebble/services/bluetooth/pairability.h>
#include <pebble/services/get_bytes/get_bytes.h>
#include <pebble/services/log_dump_endpoint.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/qr_code.h>

#define QR_URL_BUFFER_SIZE 72
#define NAME_BUFFER_SIZE   (PBL_BT_DEVICE_NAME_BUFFER_SIZE + 2)

typedef struct RecoveryFUAppData {
  Window launch_app_window;

  QRCode qr_code;
  char qr_url_buffer[QR_URL_BUFFER_SIZE];
  bool is_showing_version;
  TextLayer name_text_layer;
  char name_text_buffer[NAME_BUFFER_SIZE];

  AppTimer *spinner_close_timer;

  //! Is the mobile app currently connected (comm session is up?)
  bool is_pebble_mobile_app_connected;
  //! Has the mobile app ever connected during this boot? Used to avoid flickering the layout
  //! for brief disconnects.
  bool has_pebble_mobile_app_connected;
  bool is_pairing_allowed;
  bool spinner_is_visible;
  bool spinner_should_close;

  struct pbl_wire_subscriber pebble_mobile_app_subscriber;
  struct pbl_wire_subscriber bt_connection_subscriber;
#ifdef CONFIG_SERVICE_GET_BYTES
  struct pbl_wire_subscriber get_bytes_subscriber;
#endif
#ifdef CONFIG_SERVICE_LOG_DUMP_ENDPOINT
  struct pbl_wire_subscriber log_dump_subscriber;
#endif
  struct pbl_wire_subscriber bt_peer_name_subscriber;

  GettingStartedButtonComboState button_combo_state;
} RecoveryFUAppData;

static const char *s_qr_url_fmt = "https://qr.repebble.com/?sn=%s&model=%s";

// Unfortunately, the event_service_client_subscribe doesn't take a void *context...
static RecoveryFUAppData *s_fu_app_data;

static void prv_update_name_text(RecoveryFUAppData *data);

////////////////////////////////////////////////////////////
// Spinner Logic

static void prv_pop_spinner(void *not_used) {
  if (s_fu_app_data && s_fu_app_data->spinner_should_close) {
    app_window_stack_pop(false /* animated */);
    s_fu_app_data->spinner_is_visible = false;
    s_fu_app_data->spinner_should_close = false;
  }
}

static void prv_show_spinner(RecoveryFUAppData *data) {
  if (!data->spinner_is_visible) {
    Window *spinner_window = spinner_ui_window_get(PBL_IF_COLOR_ELSE(GColorRed, GColorDarkGray));
    app_window_stack_push(spinner_window, false /* animated */);
  }
  data->spinner_is_visible = true;
  data->spinner_should_close = false;
}

static void prv_hide_spinner(RecoveryFUAppData *data) {
  data->spinner_should_close = true;
  data->spinner_close_timer = app_timer_register(3000, prv_pop_spinner, data);
}

////////////////////////////////////////////////////////////
// Button Handlers
static void prv_select_combo_callback(void *cb_data) {
  // When the user holds select for a long period of time, toggle between showing the help URL
  // and the version of the firmware.

  RecoveryFUAppData *data = app_state_get_user_data();
  data->is_showing_version = !data->is_showing_version;

  prv_update_name_text(data);
}

static void prv_raw_down_handler(ClickRecognizerRef recognizer, void *context) {
  RecoveryFUAppData *data = app_state_get_user_data();

  getting_started_button_combo_button_pressed(&data->button_combo_state,
                                              click_recognizer_get_button_id(recognizer));
}

static void prv_raw_up_handler(ClickRecognizerRef recognizer, void *context) {
  RecoveryFUAppData *data = app_state_get_user_data();

  getting_started_button_combo_button_released(&data->button_combo_state,
                                               click_recognizer_get_button_id(recognizer));
}

static void prv_click_configure(void *context) {
  window_raw_click_subscribe(BUTTON_ID_UP, prv_raw_down_handler, prv_raw_up_handler, nullptr);
  window_raw_click_subscribe(BUTTON_ID_SELECT, prv_raw_down_handler, prv_raw_up_handler, nullptr);
  window_raw_click_subscribe(BUTTON_ID_DOWN, prv_raw_down_handler, prv_raw_up_handler, nullptr);
}

////////////////////////////////////////////////////////////
// Windows

static void prv_update_name_text(RecoveryFUAppData *data) {
  const bool connected = bt_link_is_connected();

  // Set the name text
  if (data->is_showing_version) {
    size_t len = PBL_MIN(strlen(PBL_VERSION_TAG), sizeof(data->name_text_buffer) - 1);
    memcpy(data->name_text_buffer, PBL_VERSION_TAG, len);
    data->name_text_buffer[len] = '\0';
  } else if ((pbl_pp_session_get_system() != nullptr) && connected) {
    // If we have connected to a device and we have a connection to the mobile app, show the device
    // name (we are required to have a connection to mobile app to get the name).
    bt_link_copy_peer_name(data->name_text_buffer, PBL_BT_DEVICE_NAME_BUFFER_SIZE);
  } else {
    // If we aren't connected and/or don't have a session, display the name of the device
    // so it's easier for a user to figure out what they should be trying to connect to
    bt_local_id_copy_device_name(data->name_text_buffer);

    // For debugging purposes, we are going to add -'s to the beginning and end of the name
    // if we are connected to a BLE device but don't have a session
    if (connected) {
      memmove(&data->name_text_buffer[1], &data->name_text_buffer[0],
              PBL_BT_DEVICE_NAME_BUFFER_SIZE);
      data->name_text_buffer[0] = '-';
      strcat(data->name_text_buffer, "-");
    }
  }
  text_layer_set_text(&data->name_text_layer, data->name_text_buffer);
}

static void prv_window_load(Window *window) {
  struct RecoveryFUAppData *data = (struct RecoveryFUAppData *)window_get_user_data(window);

  char serial_number[MFG_SERIAL_NUMBER_SIZE + 1];
  char model_name[MFG_INFO_MODEL_STRING_LENGTH];

  mfg_info_get_serialnumber(serial_number, sizeof(serial_number));
  mfg_info_get_model(model_name);

  snprintf(data->qr_url_buffer, QR_URL_BUFFER_SIZE, s_qr_url_fmt, serial_number, model_name);

  QRCode *qr_code = &data->qr_code;
  const GRect qr_frame = prf_qr_code_frame(window->layer.bounds, 20);
  qr_code_init_with_parameters(qr_code, &qr_frame, data->qr_url_buffer, strlen(data->qr_url_buffer),
                               QRCodeECCMedium, GColorBlack, GColorWhite);
  layer_add_child(&window->layer, &qr_code->layer);

#if defined(CONFIG_PLATFORM_EMERY) || defined(CONFIG_PLATFORM_GABBRO)
  const uint16_t name_height = 30;
#else
  const uint16_t name_height = 20;
#endif

  TextLayer *name_text_layer = &data->name_text_layer;
  text_layer_init_with_parameters(
      name_text_layer,
      &GRect(0, window->layer.bounds.size.h - PBL_IF_RECT_ELSE(name_height, name_height + 10),
             window->layer.bounds.size.w, name_height),
      nullptr,
#if defined(CONFIG_PLATFORM_EMERY) || defined(CONFIG_PLATFORM_GABBRO)
      fonts_get_system_font(FONT_KEY_GOTHIC_24),
#else
      fonts_get_system_font(FONT_KEY_GOTHIC_14),
#endif
      GColorBlack, GColorWhite, GTextAlignmentCenter, GTextOverflowModeTrailingEllipsis);
  layer_add_child(&window->layer, &name_text_layer->layer);
  data->is_showing_version = false;

  prv_update_name_text(data);
}

static void prv_push_window(struct RecoveryFUAppData *data) {
  Window *window = &data->launch_app_window;

  window_init(window, WINDOW_NAME("First Use / Recovery"));
  window_set_user_data(window, data);
  window_set_window_handlers(window, &(WindowHandlers){
                                       .load = prv_window_load,
                                     });
  window_set_click_config_provider_with_context(window, prv_click_configure, window);

  window_set_fullscreen(window, true);
  window_set_overrides_back_button(window, true);

  const bool animated = false;
  app_window_stack_push(window, animated);
}

////////////////////
// App Event Handler + Loop

static void prv_allow_pairing(RecoveryFUAppData *data, bool allow) {
  if (data->is_pairing_allowed == allow) {
    return;
  }
  data->is_pairing_allowed = allow;
  if (allow) {
    bt_pairability_use();
  } else {
    bt_pairability_release();
  }
}

static void prv_pebble_mobile_app_changed(void *data, void *context) {
  if (!s_fu_app_data) {
    return;
  }

  const PebbleCommSessionEvent event = comm_session_event_unpack(data);
  if (!event.is_system) {
    return;
  }

  const bool is_connected = event.is_open;

  s_fu_app_data->is_pebble_mobile_app_connected = is_connected;
  if (is_connected) {
    s_fu_app_data->has_pebble_mobile_app_connected = true;
    bt_link_read_peer_name();
  } else {
    // The app may have started with a session already open
    prv_allow_pairing(s_fu_app_data, true);
  }
  prv_update_name_text(s_fu_app_data);
}

static void prv_bt_changed(void *data, void *context) {
  if (!s_fu_app_data) {
    return;
  }
  prv_update_name_text(s_fu_app_data);
}

static void prv_debug_info_transfer_handler(void *data, void *context) {
  if (!s_fu_app_data) {
    return;
  }
  if ((bool)(uintptr_t)data) {
    prv_show_spinner(s_fu_app_data);
  } else {
    prv_hide_spinner(s_fu_app_data);
  }
}

////////////////////
// App boilerplate

static void handle_init(void) {
  launcher_block_popups(true);

  RecoveryFUAppData *data = app_malloc_check(sizeof(RecoveryFUAppData));
  s_fu_app_data = data;

  *data = (RecoveryFUAppData){};
  app_state_set_user_data(data);

  const bool is_connected = (pbl_pp_session_get_system() != nullptr);
  data->is_pebble_mobile_app_connected = is_connected;
  prv_allow_pairing(data, !is_connected);

  data->pebble_mobile_app_subscriber = (struct pbl_wire_subscriber){
    .chan = &comm_session_chan,
    .fn = prv_pebble_mobile_app_changed,
  };
  pbl_wire_subscribe(&data->pebble_mobile_app_subscriber);

#ifdef CONFIG_SERVICE_GET_BYTES
  data->get_bytes_subscriber = (struct pbl_wire_subscriber){
    .chan = &get_bytes_chan,
    .fn = prv_debug_info_transfer_handler,
  };
  pbl_wire_subscribe(&data->get_bytes_subscriber);
#endif
#ifdef CONFIG_SERVICE_LOG_DUMP_ENDPOINT
  data->log_dump_subscriber = (struct pbl_wire_subscriber){
    .chan = &log_dump_chan,
    .fn = prv_debug_info_transfer_handler,
  };
  pbl_wire_subscribe(&data->log_dump_subscriber);
#endif

  data->bt_connection_subscriber = (struct pbl_wire_subscriber){
    .chan = &bt_connection_chan,
    .fn = prv_bt_changed,
  };
  pbl_wire_subscribe(&data->bt_connection_subscriber);

  data->bt_peer_name_subscriber = (struct pbl_wire_subscriber){
    .chan = &bt_peer_name_chan,
    .fn = prv_bt_changed,
  };
  pbl_wire_subscribe(&data->bt_peer_name_subscriber);

  getting_started_button_combo_init(&data->button_combo_state, prv_select_combo_callback);

  prv_push_window(data);
}

static void handle_deinit(void) {
  RecoveryFUAppData *data = app_state_get_user_data();

  getting_started_button_combo_deinit(&data->button_combo_state);

  pbl_wire_unsubscribe(&data->pebble_mobile_app_subscriber);
  pbl_wire_unsubscribe(&data->bt_connection_subscriber);
#ifdef CONFIG_SERVICE_GET_BYTES
  pbl_wire_unsubscribe(&data->get_bytes_subscriber);
#endif
#ifdef CONFIG_SERVICE_LOG_DUMP_ENDPOINT
  pbl_wire_unsubscribe(&data->log_dump_subscriber);
#endif
  pbl_wire_unsubscribe(&data->bt_peer_name_subscriber);

  app_window_stack_pop_all(false);

  prv_allow_pairing(data, false);

  app_free(data);
  s_fu_app_data = nullptr;

  launcher_block_popups(false);
}

static void prv_main(void) {
  handle_init();

  app_event_loop();

  handle_deinit();
}

const PebbleProcessMd *recovery_first_use_app_get_app_info(void) {
  static const PebbleProcessMdSystem s_recovery_first_use_app = {
    .common =
        {
          .main_func = prv_main,
          .visibility = ProcessVisibilityHidden,
          // UUID: 85b80081-d78f-41aa-96fa-a821c79f3f0f
          .uuid =
              {0x85, 0xb8, 0x00, 0x81, 0xd7, 0x8f, 0x41, 0xaa, 0x96, 0xfa, 0xa8, 0x21, 0xc7, 0x9f,
               0x3f, 0x0f},
        },
    .name = "Getting Started",
    .run_level = ProcessAppRunLevelSystem,
  };
  return (const PebbleProcessMd *)&s_recovery_first_use_app;
}
