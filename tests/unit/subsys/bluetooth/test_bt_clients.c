/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/clients/op_queue.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/clients/gap.h>
#include <pbl/bluetooth/clients/service_changed.h>
#include <pbl/kernel/malloc.h>

#include <fake_gattc_service.h>
#include <host/ble_hs.h>
#include <os/os_mbuf.h>
#include <pbl_test.h>
#include <services/gatt/ble_svc_gatt.h>
#include <stubs_pbl_malloc.h>

#define CONN_HANDLE 3

/* ---- the Service Changed client ---- */

static struct pbl_bt_service_changed_client s_client;
static int s_num_changed;
static uint16_t s_changed_start;
static uint16_t s_changed_end;

static void prv_changed(struct pbl_bt_service_changed_client *client, uint16_t start_handle,
                        uint16_t end_handle) {
  pbl_test_assert_ptr_eq(client, &s_client);
  s_num_changed++;
  s_changed_start = start_handle;
  s_changed_end = end_handle;
}

PBL_TEST_SETUP(bt_service_changed) {
  fake_gattc_service_init();
  s_num_changed = 0;
  pbl_test_assert_eq(pbl_bt_service_changed_client_start(&s_client, CONN_HANDLE, prv_changed), 0);
}

PBL_TEST_TEARDOWN(bt_service_changed) {
  pbl_bt_service_changed_client_stop(&s_client);
  pbl_test_assert(!fake_gattc_service_is_started());
}

PBL_TEST(bt_service_changed, looks_for_the_characteristic) {
  pbl_test_assert(fake_gattc_service_is_started());
  pbl_test_assert_eq(BLE_UUID16(s_client.svc.svc_uuid)->value, BLE_GATT_SVC_UUID16);
  pbl_test_assert_eq(s_client.svc.num_chrs, 1);
  pbl_test_assert_eq(BLE_UUID16(s_client.svc.chr_uuids[0])->value,
                     BLE_SVC_GATT_CHR_SERVICE_CHANGED_UUID16);
  pbl_test_assert_eq(s_client.svc.notifying_chrs, 1U);
  pbl_test_assert_ptr_eq(s_client.svc.chrs, s_client.chrs);
}

PBL_TEST(bt_service_changed, reports_the_changed_range) {
  static const uint8_t range[] = {0x10, 0x00, 0xff, 0xff};

  fake_gattc_service_discovered(0);
  fake_gattc_service_notified(0, range, sizeof(range));
  pbl_test_assert_eq(s_num_changed, 1);
  pbl_test_assert_eq(s_changed_start, 0x0010);
  pbl_test_assert_eq(s_changed_end, 0xffff);
}

PBL_TEST(bt_service_changed, reports_every_handle_once_subscribed) {
  fake_gattc_service_discovered(0);
  pbl_test_assert_eq(s_num_changed, 0);

  /* What changed before was not indicated */
  fake_gattc_service_subscribed(0, true, 0);
  pbl_test_assert_eq(s_num_changed, 1);
  pbl_test_assert_eq(s_changed_start, 0x0001);
  pbl_test_assert_eq(s_changed_end, 0xffff);
}

PBL_TEST(bt_service_changed, failed_subscription) {
  fake_gattc_service_discovered(0);
  fake_gattc_service_subscribed(0, true, BLE_HS_ENOTCONN);
  fake_gattc_service_subscribed(0, false, 0);
  pbl_test_assert_eq(s_num_changed, 0);
}

PBL_TEST(bt_service_changed, ignores_malformed_indications) {
  static const uint8_t range[] = {0x10, 0x00, 0xff, 0xff, 0x00};

  fake_gattc_service_notified(0, range, 3);
  fake_gattc_service_notified(0, range, sizeof(range));
  pbl_test_assert_eq(s_num_changed, 0);
}

PBL_TEST(bt_service_changed, failed_discovery) {
  /* Nothing to subscribe to; the client stays started */
  fake_gattc_service_discovered(BLE_HS_ENOENT);
  pbl_test_assert(fake_gattc_service_is_started());
}

PBL_TEST(bt_service_changed, notify_rx_goes_to_the_service) {
  pbl_test_assert(!pbl_bt_service_changed_client_notify_rx(&s_client, CONN_HANDLE, 5, nullptr));
}

/* ---- the GAP client ---- */

static pbl_bt__gattc_op_start_fn_t s_op_start;
static void *s_op_ctx;
static int s_push_rc;
static int s_num_completed;

int pbl_bt__gattc_op_queue_push(pbl_bt__gattc_op_start_fn_t start, void *ctx) {
  if (s_push_rc != 0) {
    return s_push_rc;
  }
  pbl_test_assert(s_op_start == nullptr);
  s_op_start = start;
  s_op_ctx = ctx;
  return 0;
}

/* The queue frees the context of the operation done */
void pbl_bt__gattc_op_queue_complete(void) {
  pbl_test_assert(s_op_start != nullptr);
  s_num_completed++;
  pbl_free(s_op_ctx);
  s_op_start = nullptr;
  s_op_ctx = nullptr;
}

static ble_gatt_attr_fn *s_read_cb;
static void *s_read_arg;
static int s_read_rc;

int ble_gattc_read_by_uuid(uint16_t conn_handle, uint16_t start_handle, uint16_t end_handle,
                           const ble_uuid_t *uuid, ble_gatt_attr_fn *cb, void *cb_arg) {
  pbl_test_assert_eq(conn_handle, CONN_HANDLE);
  pbl_test_assert_eq(start_handle, 1);
  pbl_test_assert_eq(end_handle, UINT16_MAX);
  pbl_test_assert_eq(BLE_UUID16(uuid)->value, 0x2A00);
  s_read_cb = cb;
  s_read_arg = cb_arg;
  return s_read_rc;
}

struct fake_mbuf {
  struct os_mbuf om;
  struct os_mbuf_pkthdr hdr;
  uint8_t data[64];
};

int os_mbuf_copydata(const struct os_mbuf *om, int off, int len, void *dst) {
  pbl_test_assert(off + len <= om->om_len);
  memcpy(dst, om->om_data + off, len);
  return 0;
}

static int s_num_names;
static uint16_t s_name_handle;
static char s_name[64];

static void prv_name(uint16_t conn_handle, const char *name) {
  s_num_names++;
  s_name_handle = conn_handle;
  strncpy(s_name, name, sizeof(s_name) - 1);
}

/* The peer answers the read that runs */
static void prv_answer(const char *name) {
  struct fake_mbuf m = {};
  struct ble_gatt_attr attr = {.handle = 3, .om = &m.om};
  const struct ble_gatt_error ok = {.status = 0};
  const struct ble_gatt_error done = {.status = BLE_HS_EDONE};
  const size_t len = strlen(name);

  m.om.om_data = m.data;
  m.om.om_pkthdr_len = sizeof(m.hdr);
  m.om.om_len = len;
  m.hdr.omp_len = len;
  memcpy(m.data, name, len);

  pbl_test_assert_eq(s_read_cb(CONN_HANDLE, &ok, &attr, s_read_arg), 0);
  pbl_test_assert_eq(s_read_cb(CONN_HANDLE, &done, nullptr, s_read_arg), 0);
}

PBL_TEST_SETUP(bt_gapc) {
  s_op_start = nullptr;
  s_op_ctx = nullptr;
  s_push_rc = 0;
  s_num_completed = 0;
  s_read_cb = nullptr;
  s_read_rc = 0;
  s_num_names = 0;
  memset(s_name, 0, sizeof(s_name));
}

PBL_TEST_TEARDOWN(bt_gapc) {
  pbl_test_assert(s_op_start == nullptr);
}

PBL_TEST(bt_gapc, reads_the_name) {
  pbl_bt_gapc_read_name(CONN_HANDLE, prv_name);
  pbl_test_assert(s_op_start != nullptr);
  pbl_test_assert(s_read_cb == nullptr);

  pbl_test_assert_eq(s_op_start(s_op_ctx), 0);
  prv_answer("Phone");
  pbl_test_assert_eq(s_num_names, 1);
  pbl_test_assert_eq(s_name_handle, CONN_HANDLE);
  pbl_test_assert_str_eq(s_name, "Phone");
  pbl_test_assert_eq(s_num_completed, 1);
}

PBL_TEST(bt_gapc, long_name_is_truncated) {
  pbl_bt_gapc_read_name(CONN_HANDLE, prv_name);
  pbl_test_assert_eq(s_op_start(s_op_ctx), 0);
  prv_answer("A name longer than the buffer holds");
  pbl_test_assert_eq(strlen(s_name), PBL_BT_DEVICE_NAME_BUFFER_SIZE - 1);
  pbl_test_assert_str_eq(s_name, "A name longer than ");
}

PBL_TEST(bt_gapc, failed_read_gives_no_name) {
  const struct ble_gatt_error err = {.status = BLE_HS_ATT_ERR(BLE_ATT_ERR_ATTR_NOT_FOUND)};

  pbl_bt_gapc_read_name(CONN_HANDLE, prv_name);
  pbl_test_assert_eq(s_op_start(s_op_ctx), 0);
  pbl_test_assert_eq(s_read_cb(CONN_HANDLE, &err, nullptr, s_read_arg), 0);
  pbl_test_assert_eq(s_num_names, 0);
  pbl_test_assert_eq(s_num_completed, 1);
}

PBL_TEST(bt_gapc, refused_read_is_reported_to_the_queue) {
  void *ctx;

  pbl_bt_gapc_read_name(CONN_HANDLE, prv_name);
  s_read_rc = BLE_HS_ENOTCONN;
  pbl_test_assert_eq(s_op_start(s_op_ctx), BLE_HS_ENOTCONN);

  /* The queue drops it */
  ctx = s_op_ctx;
  s_op_start = nullptr;
  s_op_ctx = nullptr;
  pbl_free(ctx);
  pbl_test_assert_eq(s_num_names, 0);
}

PBL_TEST(bt_gapc, full_queue) {
  s_push_rc = -ENOMEM;
  pbl_bt_gapc_read_name(CONN_HANDLE, prv_name);
  pbl_test_assert(s_op_start == nullptr);
}

PBL_TEST(bt_gapc, out_of_memory) {
  stub_pbl_malloc_set_should_fail(true);
  pbl_bt_gapc_read_name(CONN_HANDLE, prv_name);
  stub_pbl_malloc_set_should_fail(false);
  pbl_test_assert(s_op_start == nullptr);
}
