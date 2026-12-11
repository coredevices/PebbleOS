/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "transports/gatt/ppogatt_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/gatts.h>
#include <pbl/kernel/section.h>

#include <fff.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <os/os_mbuf.h>
#include <pbl_test.h>
#include <stubs_pbl_malloc.h>

#define CONN 7U

FAKE_VALUE_FUNC(int, pbl_bt_gatts_add, const struct ble_gatt_svc_def *);
FAKE_VALUE_FUNC(int, pbl_bt_gatts_notify, uint16_t, uint16_t, const void *, uint16_t);
FAKE_VALUE_FUNC(int, ble_gap_event_listener_register, struct ble_gap_event_listener *,
                ble_gap_event_fn *, void *);
FAKE_VALUE_FUNC(int, ble_hs_mbuf_to_flat, const struct os_mbuf *, void *, uint16_t, uint16_t *);
FAKE_VOID_FUNC(ppogatt_reversed_service_subscribed, uint16_t);
FAKE_VOID_FUNC(ppogatt_reversed_service_unsubscribed, uint16_t);
FAKE_VOID_FUNC(ppogatt_reversed_service_data_written, uint16_t, uint8_t *, uint16_t);

#define FAKES(FAKE)                           \
  FAKE(pbl_bt_gatts_add)                      \
  FAKE(pbl_bt_gatts_notify)                   \
  FAKE(ble_gap_event_listener_register)       \
  FAKE(ble_hs_mbuf_to_flat)                   \
  FAKE(ppogatt_reversed_service_subscribed)   \
  FAKE(ppogatt_reversed_service_unsubscribed) \
  FAKE(ppogatt_reversed_service_data_written)

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_bt_gatts_service, bt_gatts);

// A packet header mbuf, as the host hands writes over
static struct {
  struct os_mbuf om;
  struct os_mbuf_pkthdr hdr;
} s_pkt;
static uint8_t s_pkt_data[64];

static uint8_t s_written[64];
static uint16_t s_written_len;

static const struct ble_gatt_svc_def *s_svcs;
static ble_gap_event_fn *s_gap_fn;

static int prv_gatts_add(const struct ble_gatt_svc_def *svcs) {
  s_svcs = svcs;
  return 0;
}

static int prv_listener_register(struct ble_gap_event_listener *listener, ble_gap_event_fn *fn,
                                 void *arg) {
  s_gap_fn = fn;
  return 0;
}

static int prv_to_flat(const struct os_mbuf *om, void *flat, uint16_t max_len,
                       uint16_t *out_copy_len) {
  uint16_t len = OS_MBUF_PKTLEN(om);

  pbl_test_assert(len <= max_len);
  memcpy(flat, s_pkt_data, len);
  *out_copy_len = len;
  return 0;
}

static void prv_data_written(uint16_t conn_handle, uint8_t *buf, uint16_t len) {
  memcpy(s_written, buf, len);
  s_written_len = len;
  free(buf);
}

static int prv_add(void) {
  unsigned int n = 0U;
  int ret = 0;

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_bt_gatts_service, bt_gatts, svc) {
    ret = svc->add();
    n++;
  }
  pbl_test_assert_eq(n, 1);
  return ret;
}

static const struct ble_gatt_chr_def *prv_chr(unsigned int i) {
  pbl_test_assert(s_svcs != nullptr);
  return &s_svcs[0].characteristics[i];
}

static int prv_write(uint8_t op, const void *data, uint16_t len) {
  struct ble_gatt_access_ctxt ctxt = {.op = op, .om = &s_pkt.om};

  memcpy(s_pkt_data, data, len);
  s_pkt.hdr.omp_len = len;
  return prv_chr(1U)->access_cb(CONN, 0U, &ctxt, nullptr);
}

static void prv_assert_uuid(const ble_uuid_t *uuid, const ble_uuid128_t *expected) {
  pbl_test_assert_eq(uuid->type, BLE_UUID_TYPE_128);
  pbl_test_assert_mem_eq(((const ble_uuid128_t *)uuid)->value, expected->value, 16U);
}

static void prv_subscribe(uint16_t attr, bool prev, bool cur) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_SUBSCRIBE,
    .subscribe = {
      .conn_handle = CONN,
      .attr_handle = attr,
      .prev_notify = prev,
      .cur_notify = cur,
    },
  };

  pbl_test_assert(s_gap_fn != nullptr);
  pbl_test_assert_eq(s_gap_fn(&event, nullptr), 0);
}

PBL_TEST_SETUP(ppogatt_reversed_service) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  pbl_bt_gatts_add_fake.custom_fake = prv_gatts_add;
  ble_gap_event_listener_register_fake.custom_fake = prv_listener_register;
  ble_hs_mbuf_to_flat_fake.custom_fake = prv_to_flat;
  ppogatt_reversed_service_data_written_fake.custom_fake = prv_data_written;
  stub_pbl_malloc_set_should_fail(false);
  s_written_len = 0U;
  s_svcs = nullptr;
  s_gap_fn = nullptr;

  pbl_test_assert_eq(prv_add(), 0);
  // The host gives the characteristics their handles as it registers them
  *prv_chr(0U)->val_handle = 0x42U;
  *prv_chr(1U)->val_handle = 0x45U;
}

PBL_TEST(ppogatt_reversed_service, service) {
  static const ble_uuid128_t svc = PPOGATT_UUID128_INIT(PPOGATT_REVERSED_SERVICE_UUID);
  static const ble_uuid128_t data = PPOGATT_UUID128_INIT(PPOGATT_REVERSED_DATA_CHARACTERISTIC_UUID);
  static const ble_uuid128_t data_wr =
      PPOGATT_UUID128_INIT(PPOGATT_REVERSED_DATA_WR_CHARACTERISTIC_UUID);

  pbl_test_assert_eq(s_svcs[0].type, BLE_GATT_SVC_TYPE_PRIMARY);
  prv_assert_uuid(s_svcs[0].uuid, &svc);
  pbl_test_assert_eq(s_svcs[1].type, 0);

  prv_assert_uuid(prv_chr(0U)->uuid, &data);
  pbl_test_assert_eq(prv_chr(0U)->flags, BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC);
  prv_assert_uuid(prv_chr(1U)->uuid, &data_wr);
  pbl_test_assert_eq(prv_chr(1U)->flags, BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC);
  pbl_test_assert(prv_chr(2U)->uuid == nullptr);
}

PBL_TEST(ppogatt_reversed_service, add_errors) {
  // Registered already, at a restart of the stack
  ble_gap_event_listener_register_fake.custom_fake = nullptr;
  ble_gap_event_listener_register_fake.return_val = BLE_HS_EALREADY;
  pbl_test_assert_eq(prv_add(), 0);

  ble_gap_event_listener_register_fake.return_val = BLE_HS_ENOMEM;
  pbl_test_assert_eq(prv_add(), -EIO);

  pbl_bt_gatts_add_fake.custom_fake = nullptr;
  pbl_bt_gatts_add_fake.return_val = -ENOMEM;
  ble_gap_event_listener_register_fake.call_count = 0U;
  pbl_test_assert_eq(prv_add(), -ENOMEM);
  pbl_test_assert_eq(ble_gap_event_listener_register_fake.call_count, 0);
}

PBL_TEST(ppogatt_reversed_service, read_refused) {
  struct ble_gatt_access_ctxt ctxt = {.op = BLE_GATT_ACCESS_OP_READ_CHR};

  pbl_test_assert_eq(prv_chr(0U)->access_cb(CONN, 0x42U, &ctxt, nullptr),
                     BLE_ATT_ERR_READ_NOT_PERMITTED);
}

PBL_TEST(ppogatt_reversed_service, write) {
  pbl_test_assert_eq(prv_write(BLE_GATT_ACCESS_OP_WRITE_CHR, "hello", 5U), 0);
  pbl_test_assert_eq(ppogatt_reversed_service_data_written_fake.call_count, 1);
  pbl_test_assert_eq(ppogatt_reversed_service_data_written_fake.arg0_val, CONN);
  pbl_test_assert_eq(s_written_len, 5);
  pbl_test_assert_mem_eq(s_written, "hello", 5U);
}

PBL_TEST(ppogatt_reversed_service, write_errors) {
  // Empty: nothing to hand over
  pbl_test_assert_eq(prv_write(BLE_GATT_ACCESS_OP_WRITE_CHR, "", 0U), 0);

  pbl_test_assert_eq(prv_write(BLE_GATT_ACCESS_OP_READ_CHR, "x", 1U), BLE_ATT_ERR_UNLIKELY);

  stub_pbl_malloc_set_should_fail(true);
  pbl_test_assert_eq(prv_write(BLE_GATT_ACCESS_OP_WRITE_CHR, "x", 1U),
                     BLE_ATT_ERR_INSUFFICIENT_RES);
  stub_pbl_malloc_set_should_fail(false);

  ble_hs_mbuf_to_flat_fake.custom_fake = nullptr;
  ble_hs_mbuf_to_flat_fake.return_val = BLE_HS_EINVAL;
  pbl_test_assert_eq(prv_write(BLE_GATT_ACCESS_OP_WRITE_CHR, "x", 1U), BLE_ATT_ERR_UNLIKELY);

  pbl_test_assert_eq(ppogatt_reversed_service_data_written_fake.call_count, 0);
}

PBL_TEST(ppogatt_reversed_service, subscribe) {
  prv_subscribe(0x42U, false, true);
  pbl_test_assert_eq(ppogatt_reversed_service_subscribed_fake.call_count, 1);
  pbl_test_assert_eq(ppogatt_reversed_service_subscribed_fake.arg0_val, CONN);

  // No change
  prv_subscribe(0x42U, true, true);
  pbl_test_assert_eq(ppogatt_reversed_service_subscribed_fake.call_count, 1);

  prv_subscribe(0x42U, true, false);
  pbl_test_assert_eq(ppogatt_reversed_service_unsubscribed_fake.call_count, 1);
  pbl_test_assert_eq(ppogatt_reversed_service_unsubscribed_fake.arg0_val, CONN);

  // Another characteristic
  prv_subscribe(0x99U, false, true);
  pbl_test_assert_eq(ppogatt_reversed_service_subscribed_fake.call_count, 1);
}

PBL_TEST(ppogatt_reversed_service, other_gap_events) {
  struct ble_gap_event event = {.type = BLE_GAP_EVENT_CONNECT};

  pbl_test_assert_eq(s_gap_fn(&event, nullptr), 0);
  pbl_test_assert_eq(ppogatt_reversed_service_subscribed_fake.call_count, 0);
}

PBL_TEST(ppogatt_reversed_service, notify) {
  const uint8_t data[3] = {1, 2, 3};

  pbl_bt_gatts_notify_fake.return_val = -ENOTCONN;
  pbl_test_assert_eq(ppogatt_reversed_service_notify(CONN, data, sizeof(data)), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_gatts_notify_fake.arg0_val, CONN);
  pbl_test_assert_eq(pbl_bt_gatts_notify_fake.arg1_val, 0x42);
  pbl_test_assert_ptr_eq(pbl_bt_gatts_notify_fake.arg2_val, data);
  pbl_test_assert_eq(pbl_bt_gatts_notify_fake.arg3_val, 3);
}
