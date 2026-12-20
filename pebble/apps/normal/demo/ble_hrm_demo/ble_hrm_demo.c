/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include "ble_hrm_demo.h"

#include <stdio.h>

#include <pbl/util/size.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_logging.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/ble_central.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/ui/ui.h>

/* The Heart Rate service, and its measurement characteristic. */
#define HR_SERVICE     0x180D
#define HR_MEASUREMENT 0x2A37

typedef struct {
  Window *window;
  TextLayer *bpm_layer;
  TextLayer *status_layer;
  char bpm_text[8];
  char status_text[64];
  uint32_t num_values;
  BLEConnection conn;
  bool scanning;
} BLEHrmDemoData;

static void prv_status(BLEHrmDemoData *data, const char *status) {
  APP_LOG(APP_LOG_LEVEL_DEBUG, "%s", status);
  text_layer_set_text(data->status_layer, status);
}

/* Short enough for the screen, with the number for the API's docs. */
static const char *prv_result_name(BLECentralResult result) {
  static const char *const names[] = {
    [BLECentralResultOk] = "ok",
    [BLECentralResultErrorNotSupported] = "not supported",
    [BLECentralResultErrorInvalidArgs] = "invalid args",
    [BLECentralResultErrorBusy] = "busy",
    [BLECentralResultErrorNoResources] = "no resources",
    [BLECentralResultErrorNotConnected] = "not connected",
    [BLECentralResultErrorBluetoothOff] = "Bluetooth off",
    [BLECentralResultErrorTimeout] = "timeout",
    [BLECentralResultErrorNotFound] = "not found",
    [BLECentralResultErrorCancelled] = "cancelled",
    [BLECentralResultErrorUnknown] = "unknown",
    [BLECentralResultErrorPermissionDenied] = "permission denied",
  };

  if (result >= BLECentralResultAttErrorBase) {
    return "ATT error";
  }
  return ((size_t)result < PBL_ARRAY_SIZE(names) && names[result] != nullptr) ? names[result] : "?";
}

/* A failed step: what, why, and what to do. */
static void prv_failed(BLEHrmDemoData *data, const char *what, BLECentralResult result) {
  snprintf(data->status_text, sizeof(data->status_text), "%s\n%s (0x%x)\nSelect: look again", what,
           prv_result_name(result), (unsigned int)result);
  prv_status(data, data->status_text);
}

static void prv_scan(BLEHrmDemoData *data) {
  const Uuid service = BLE_SIG_UUID(HR_SERVICE);
  const BLECentralResult result = ble_central_scan_start(&(BLEScanFilter){
    .service_uuids = &service,
    .num_service_uuids = 1,
    .filter_duplicates = true,
    .duration_ms = 30000,
  });

  data->scanning = (result == BLECentralResultOk);
  if (result != BLECentralResultOk) {
    prv_failed(data, "Cannot scan", result);
  } else {
    prv_status(data, "Looking for a strap...");
  }
}

static void prv_scan_report(const BLEScanReport *report, void *context) {
  BLEHrmDemoData *data = context;

  if (!report->connectable || data->conn != 0U) {
    return;
  }
  ble_central_scan_stop();
  const BLECentralResult result =
      ble_central_connect(&report->address, 0, BLECentralPriorityLowPower, &data->conn);
  if (result != BLECentralResultOk) {
    data->conn = 0U;
    prv_failed(data, "Cannot connect", result);
    return;
  }
  snprintf(data->status_text, sizeof(data->status_text), "Found one, %d dBm\nConnecting...",
           report->rssi);
  prv_status(data, data->status_text);
}

static void prv_scan_stopped(BLECentralResult result, void *context) {
  BLEHrmDemoData *data = context;

  data->scanning = false;
  if (data->conn != 0U) {
    return;
  }
  if (result == BLECentralResultOk || result == BLECentralResultErrorTimeout) {
    prv_status(data, "No strap found\nSelect: look again");
  } else {
    prv_failed(data, "Scan stopped", result);
  }
}

static void prv_connected(BLEConnection conn, BLECentralResult result, void *context) {
  BLEHrmDemoData *data = context;
  const Uuid service = BLE_SIG_UUID(HR_SERVICE);
  const Uuid measurement = BLE_SIG_UUID(HR_MEASUREMENT);

  if (result != BLECentralResultOk) {
    data->conn = 0U;
    prv_failed(data, "Could not connect", result);
    return;
  }
  prv_status(data, "Connected\nFinding the heart rate...");
  result = ble_central_discover(conn, &service, &measurement, 1);
  if (result != BLECentralResultOk) {
    prv_failed(data, "Cannot discover", result);
    ble_central_disconnect(conn);
  }
}

static void prv_mtu_changed(BLEConnection conn, uint16_t mtu, void *context) {
  APP_LOG(APP_LOG_LEVEL_DEBUG, "MTU %u", mtu);
}

static void prv_discovered(BLEConnection conn, BLECentralResult result,
                           const BLECharacteristic *chrs, uint8_t num, void *context) {
  BLEHrmDemoData *data = context;

  if (result != BLECentralResultOk) {
    prv_failed(data, "Discovery failed", result);
    ble_central_disconnect(conn);
    return;
  }
  if (num != 1U || chrs[0].cccd_handle == 0U) {
    snprintf(data->status_text, sizeof(data->status_text),
             "Not a heart rate strap\n%u found, CCCD 0x%x", num,
             (num != 0U) ? chrs[0].cccd_handle : 0U);
    prv_status(data, data->status_text);
    ble_central_disconnect(conn);
    return;
  }
  prv_status(data, "Connected\nSubscribing...");
  result = ble_central_subscribe(conn, &chrs[0], true);
  if (result != BLECentralResultOk) {
    prv_failed(data, "Cannot subscribe", result);
    ble_central_disconnect(conn);
  }
}

static void prv_subscribed(BLEConnection conn, uint16_t handle, BLECentralResult result,
                           void *context) {
  BLEHrmDemoData *data = context;

  if (result != BLECentralResultOk) {
    prv_failed(data, "Subscribing failed", result);
    ble_central_disconnect(conn);
    return;
  }
  data->num_values = 0U;
  prv_status(data, "Heart rate\nwaiting for a value...");
}

static void prv_notified(BLEConnection conn, uint16_t handle, const uint8_t *value, uint16_t length,
                         void *context) {
  BLEHrmDemoData *data = context;
  uint16_t bpm;

  /* Flags, then the rate in 8 or, with bit 0 of the flags, 16 bits. */
  if (length < 2U || ((value[0] & 0x01U) != 0U && length < 3U)) {
    return;
  }
  bpm = ((value[0] & 0x01U) != 0U) ? (uint16_t)(value[1] | (value[2] << 8)) : value[1];
  snprintf(data->bpm_text, sizeof(data->bpm_text), "%u", bpm);
  text_layer_set_text(data->bpm_layer, data->bpm_text);
  data->num_values++;
  snprintf(data->status_text, sizeof(data->status_text), "Heart rate\n%lu values",
           (unsigned long)data->num_values);
  prv_status(data, data->status_text);
}

static void prv_disconnected(BLEConnection conn, uint8_t reason, void *context) {
  BLEHrmDemoData *data = context;

  if (conn != data->conn) {
    return;
  }
  data->conn = 0U;
  text_layer_set_text(data->bpm_layer, "--");
  snprintf(data->status_text, sizeof(data->status_text), "Strap gone (0x%02x)\nSelect: look again",
           reason);
  prv_status(data, data->status_text);
}

static void prv_select_click(ClickRecognizerRef recognizer, void *context) {
  BLEHrmDemoData *data = context;

  if (data->conn != 0U) {
    ble_central_disconnect(data->conn);
  } else if (!data->scanning) {
    prv_scan(data);
  }
}

static void prv_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click);
}

static void prv_window_load(Window *window) {
  BLEHrmDemoData *data = window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds;

  layer_get_bounds(root, &bounds);

  data->bpm_layer = text_layer_create(GRect(0, bounds.size.h / 2 - 40, bounds.size.w, 50));
  text_layer_set_font(data->bpm_layer, fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD));
  text_layer_set_text_alignment(data->bpm_layer, GTextAlignmentCenter);
  text_layer_set_text(data->bpm_layer, "--");
  layer_add_child(root, text_layer_get_layer(data->bpm_layer));

  data->status_layer = text_layer_create(GRect(4, bounds.size.h / 2 + 12, bounds.size.w - 8, 72));
  text_layer_set_font(data->status_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18));
  text_layer_set_text_alignment(data->status_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(data->status_layer));
}

static void prv_window_unload(Window *window) {
  BLEHrmDemoData *data = window_get_user_data(window);

  text_layer_destroy(data->status_layer);
  text_layer_destroy(data->bpm_layer);
}

static void prv_init(void) {
  BLEHrmDemoData *data = app_zalloc_check(sizeof(*data));

  app_state_set_user_data(data);
  data->window = window_create();
  window_set_user_data(data->window, data);
  window_set_click_config_provider_with_context(data->window, prv_click_config, data);
  window_set_window_handlers(data->window, &(WindowHandlers){
                                             .load = prv_window_load,
                                             .unload = prv_window_unload,
                                           });
  app_window_stack_push(data->window, true);

  if (ble_central_set_handlers(
          (BLECentralHandlers){
            .scan_report = prv_scan_report,
            .scan_stopped = prv_scan_stopped,
            .connected = prv_connected,
            .disconnected = prv_disconnected,
            .mtu_changed = prv_mtu_changed,
            .discovered = prv_discovered,
            .subscribed = prv_subscribed,
            .notified = prv_notified,
          },
          data) != BLECentralResultOk) {
    prv_status(data, "This watch cannot connect to accessories");
    return;
  }
  prv_scan(data);
}

static void prv_deinit(void) {
  BLEHrmDemoData *data = app_state_get_user_data();

  /* Also done when the app exits. */
  ble_central_release();
  window_destroy(data->window);
  app_free(data);
}

static void prv_main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}

const PebbleProcessMd *ble_hrm_demo_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &prv_main,
    .name = "BLE Heart Rate",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
