/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/bluetooth/gatts.h>

#include <host/ble_att.h>
#include <host/ble_gatt.h>
#include <host/ble_uuid.h>
#include <pebble/services/bluetooth/accessory_transport.h>

static uint16_t s_tx_notify_handle;
static uint16_t s_rx_write_handle;

static int prv_access_tx(uint16_t conn_handle, uint16_t attr_handle,
                         struct ble_gatt_access_ctxt *ctxt, void *arg) {
  return BLE_ATT_ERR_REQ_NOT_SUPPORTED;
}

static int prv_access_rx_write(uint16_t conn_handle, uint16_t attr_handle,
                               struct ble_gatt_access_ctxt *ctxt, void *arg) {
  return BLE_ATT_ERR_REQ_NOT_SUPPORTED;
}

#include "accessory_transport_gatt.h"

static int prv_add(void) {
  return pbl_bt_gatts_add(s_an_transport_svc);
}

PBL_BT_GATTS_SERVICE_DEFINE(accessory_transport, 50, prv_add);

void accessory_transport_service_set_handler(AccessoryTransportNotificationHandler handler) {
}

bool accessory_transport_service_send_response(const char *feature_id, size_t feature_id_len,
                                               const uint8_t *payload, size_t payload_len,
                                               AccessoryTransportSendComplete complete, void *ctx) {
  // Recovery has no notification consumer or key store; never accept work it cannot finish.
  return false;
}
