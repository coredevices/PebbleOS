/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/bluetooth/clients/gatt.h>
#include <pbl/pp/transport.h>
#include <pbl/pp/transports/gatt.h>

#include <host/ble_gap.h>
#include <pbl_test.h>
#include <pp/transports/gatt/ppogatt_internal.h>

// Fakes
///////////////////////////////////////////////////////////

#include <fake_gatt_client_operations.h>
#include <fake_gatt_client_subscriptions.h>
#include <fake_pbl_malloc.h>
#include <fake_session.h>
#include <fake_sys_work.h>
#include <fake_work.h>

#define CONN_HANDLE (1)

static pbl_bt_characteristic_t s_characteristics[PBL_PP_GATT_CHARACTERISTIC_NUM] = {
  [PBL_PP_GATT_CHARACTERISTIC_DATA] = 01,
  [PBL_PP_GATT_CHARACTERISTIC_META] = 02,
};
#define SERIAL_NUMBER "XXXXXXXXXXXX"

uint16_t ble_att_mtu(uint16_t conn_handle) {
  return 158;
}

int ble_gap_terminate(uint16_t conn_handle, uint8_t hci_reason) {
  return 0;
}

static uint8_t s_role;

int ble_gap_conn_find(uint16_t handle, struct ble_gap_conn_desc *out_desc) {
  if (out_desc != nullptr) {
    *out_desc = (struct ble_gap_conn_desc){.sec_state.encrypted = 1, .role = s_role};
  }
  return 0;
}

bool pbl_pp_main_is_current(void) {
  return true;
}

int pbl_bt_gattc_service_start(struct pbl_bt_gattc_service *svc, uint16_t conn_handle,
                               const struct pbl_bt_gattc_service_cb *cb) {
  return 0;
}

int pbl_bt_gattc_service_rediscover(struct pbl_bt_gattc_service *svc) {
  return 0;
}

void pbl_bt_gattc_service_stop(struct pbl_bt_gattc_service *svc) {
}

int pbl_bt_gattc_service_subscribe(struct pbl_bt_gattc_service *svc, uint8_t chr, bool enable) {
  return 0;
}

int pbl_bt_gattc_service_read(struct pbl_bt_gattc_service *svc, uint8_t chr) {
  return gatt_client_op_read(s_characteristics[chr]);
}

int pbl_bt_gattc_service_write_no_rsp(struct pbl_bt_gattc_service *svc, uint8_t chr,
                                      const void *data, uint16_t len) {
  return gatt_client_op_write_without_response(s_characteristics[chr], data, len);
}

bool pbl_bt_gattc_service_notify_rx(struct pbl_bt_gattc_service *svc, uint16_t conn_handle,
                                    uint16_t attr_handle, struct os_mbuf *om) {
  return false;
}

int ppogatt_reversed_service_notify(uint16_t conn_handle, const uint8_t *buf, uint16_t len) {
  return 0;
}

void pbl_pp_main_call(void (*callback)(void *data), void *data) {
  callback(data);
}

// Helpers
///////////////////////////////////////////////////////////

extern uint32_t ppogatt_client_count(void);
extern void ppogatt_reversed_handle_subscribed(uint16_t conn_handle);
extern void ppogatt_reversed_handle_unsubscribed(uint16_t conn_handle);
extern void ppogatt_reversed_handle_data(uint16_t conn_handle, const uint8_t *buf, size_t len);

static void prv_phone_sends_reversed_reset_request(void) {
  const PPoGATTPacket reset_request = {
    .type = PPoGATTPacketTypeResetRequest,
  };
  ppogatt_reversed_handle_data(CONN_HANDLE, (const uint8_t *)&reset_request, sizeof(reset_request));
}

static void prv_phone_sends_reversed_reset_complete(void) {
  uint8_t reset_complete[sizeof(PPoGATTPacket) + sizeof(PPoGATTResetCompleteClientIDPayload)] = {};
  PPoGATTPacket *packet = (PPoGATTPacket *)reset_complete;
  packet->type = PPoGATTPacketTypeResetComplete;
  *(PPoGATTResetCompleteClientIDPayload *)packet->payload = (PPoGATTResetCompleteClientIDPayload){
    .ppogatt_max_rx_window = 25,
    .ppogatt_max_tx_window = 25
  };
  ppogatt_reversed_handle_data(CONN_HANDLE, reset_complete, sizeof(reset_complete));
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(ppogatt_reversed) {
  fake_pbl_malloc_clear_tracking();
  fake_gatt_client_op_init();
  fake_gatt_client_subscriptions_init();
  fake_comm_session_init();
  s_role = BLE_GAP_ROLE_SLAVE;
  pbl_pp_gatt_configure(&(const struct pbl_pp_gatt_config){.serial_number = SERIAL_NUMBER});
  pbl_pp_gatt_create();
  pbl_pp_gatt_discover(CONN_HANDLE);
}

PBL_TEST_TEARDOWN(ppogatt_reversed) {
  pbl_pp_gatt_destroy();
  pbl_test_assert_eq(ppogatt_client_count(), 0);
  fake_wallclock_work_cleanup();
  fake_gatt_client_op_deinit();
  fake_gatt_client_subscriptions_deinit();
  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
  fake_comm_session_cleanup();
  fake_work_cleanup();
}

// An accessory the device connected to, encrypted or not, never talks PP.
PBL_TEST(ppogatt_reversed, central_connection_is_ignored) {
  s_role = BLE_GAP_ROLE_MASTER;
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  pbl_test_assert_eq(ppogatt_client_count(), 0);
}

// A bonded phone's subscription is restored when it reconnects, while the
// phone may host forward PPoG: the forward handshake must still run.
PBL_TEST(ppogatt_reversed, subscription_does_not_block_forward) {
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  pbl_test_assert_eq(ppogatt_client_count(), 1);

  pbl_pp_gatt_handle_service_discovered(0);
  fake_gatt_client_op_assert_read(s_characteristics[PBL_PP_GATT_CHARACTERISTIC_META]);
  pbl_test_assert_eq(ppogatt_client_count(), 2);
}

// Once the phone starts the reversed handshake, reversed replaces forward.
PBL_TEST(ppogatt_reversed, reset_request_takes_over_forward) {
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  pbl_pp_gatt_handle_service_discovered(0);
  pbl_test_assert_eq(ppogatt_client_count(), 2);

  prv_phone_sends_reversed_reset_request();
  pbl_test_assert_eq(ppogatt_client_count(), 1);

  // Forward PPoG yields to the reversed session from now on.
  pbl_pp_gatt_handle_service_discovered(0);
  pbl_test_assert_eq(ppogatt_client_count(), 1);
}

PBL_TEST(ppogatt_reversed, reset_request_without_forward) {
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  prv_phone_sends_reversed_reset_request();
  pbl_test_assert_eq(ppogatt_client_count(), 1);
}

PBL_TEST(ppogatt_reversed, unsubscribe_deletes_reversed) {
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  pbl_pp_gatt_handle_service_discovered(0);
  ppogatt_reversed_handle_unsubscribed(CONN_HANDLE);
  pbl_test_assert_eq(ppogatt_client_count(), 1);
}

PBL_TEST(ppogatt_reversed, invalidate_all_keeps_reversed) {
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  pbl_pp_gatt_handle_service_discovered(0);
  pbl_test_assert_eq(ppogatt_client_count(), 2);

  pbl_pp_gatt_invalidate_all_references();
  pbl_test_assert_eq(ppogatt_client_count(), 1);

  prv_phone_sends_reversed_reset_request();
  pbl_test_assert_eq(ppogatt_client_count(), 1);
}

PBL_TEST(ppogatt_reversed, invalidate_all_keeps_open_reversed_session) {
  ppogatt_reversed_handle_subscribed(CONN_HANDLE);
  prv_phone_sends_reversed_reset_request();
  prv_phone_sends_reversed_reset_complete();
  pbl_test_assert_eq(fake_comm_session_open_call_count(), 1);

  pbl_pp_gatt_invalidate_all_references();
  pbl_pp_gatt_handle_service_discovered(0);
  pbl_test_assert_eq(ppogatt_client_count(), 1);
  pbl_test_assert_eq(fake_comm_session_close_call_count(), 0);
}
