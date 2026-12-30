/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/responsiveness.h"

#include <pbl/bluetooth/responsiveness.h>

#include <fake_rtc.h>
#include <fake_work.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <pbl_test.h>

#define CONN_HANDLE 1

#define FAST 12
#define SLOW 40

static ble_gap_event_fn *s_listener;
static struct ble_gap_conn_desc s_desc;
static struct ble_gap_upd_params s_requested;
static int s_num_requests;
static int s_request_rc;
static struct pbl_bt_responsiveness_req s_req;
static struct pbl_bt_responsiveness_req s_other_req;

int ble_gap_event_listener_register(struct ble_gap_event_listener *listener, ble_gap_event_fn *fn,
                                    void *arg) {
  s_listener = fn;
  return 0;
}

int ble_gap_conn_find(uint16_t handle, struct ble_gap_conn_desc *out_desc) {
  if (handle != CONN_HANDLE) {
    return BLE_HS_ENOTCONN;
  }

  *out_desc = s_desc;
  return 0;
}

int ble_gap_update_params(uint16_t conn_handle, const struct ble_gap_upd_params *params) {
  pbl_test_assert_eq(conn_handle, CONN_HANDLE);
  s_requested = *params;
  s_num_requests++;
  return s_request_rc;
}

static void prv_connect(void) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_CONNECT,
    .connect = {.conn_handle = CONN_HANDLE},
  };

  s_listener(&event, nullptr);
}

/* What the central answers a request with. */
static void prv_update(int status, uint16_t itvl, uint16_t latency) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_CONN_UPDATE,
    .conn_update = {.status = status, .conn_handle = CONN_HANDLE},
  };

  if (status == 0) {
    s_desc.conn_itvl = itvl;
    s_desc.conn_latency = latency;
  }
  s_listener(&event, nullptr);
}

/* Lets the time pass, running what comes due. */
static void prv_spend_seconds(uint32_t seconds) {
  uint64_t remaining = (uint64_t)seconds * PBL_TICK_HZ;

  while (true) {
    struct pbl_delayed_work *work = fake_work_get_next();

    if (work == nullptr || work->timer.timeout.expires > remaining) {
      if (work != nullptr) {
        work->timer.timeout.expires -= remaining;
      }
      fake_rtc_increment_ticks(remaining);
      return;
    }

    remaining -= work->timer.timeout.expires;
    fake_rtc_increment_ticks(work->timer.timeout.expires);
    fake_work_fire(work);
  }
}

PBL_TEST_SETUP(responsiveness) {
  fake_rtc_init(0, 0);
  fake_work_cleanup();
  s_desc = (struct ble_gap_conn_desc){.conn_handle = CONN_HANDLE, .conn_itvl = 24};
  s_num_requests = 0;
  s_request_rc = 0;

  pbl_bt__responsiveness_init();
  prv_connect();
}

PBL_TEST_TEARDOWN(responsiveness) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_DISCONNECT,
    .disconnect = {.conn = {.conn_handle = CONN_HANDLE}},
  };

  s_listener(&event, nullptr);
}

PBL_TEST(responsiveness, nothing_is_asked_for_on_its_own) {
  prv_spend_seconds(60);
  pbl_test_assert_eq(s_num_requests, 0);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MAX);
}

PBL_TEST(responsiveness, waits_after_connecting) {
  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN, 30);
  pbl_test_assert_eq(s_num_requests, 0);

  prv_spend_seconds(1);
  pbl_test_assert_eq(s_num_requests, 1);
  pbl_test_assert_eq(s_requested.itvl_max, FAST);
  pbl_test_assert_eq(s_requested.latency, 0);
}

PBL_TEST(responsiveness, lasts_as_long_as_the_longest_request) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN, 30);
  pbl_test_assert_eq(s_requested.latency, 0);
  prv_update(0, FAST, 0);

  /* Nothing is asked of the central for a request already granted. */
  pbl_bt_responsiveness_request(CONN_HANDLE, &s_other_req, PBL_BT_RESPONSE_TIME_MIN, 10);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_eq(s_num_requests, 1);

  prv_spend_seconds(11);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_eq(s_num_requests, 1);

  prv_spend_seconds(20);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MAX);
  pbl_test_assert_eq(s_num_requests, 2);
  pbl_test_assert_eq(s_requested.latency, 4);
}

PBL_TEST(responsiveness, release_is_delayed) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN,
                                PBL_BT_RESPONSE_TIME_FOREVER);
  prv_update(0, FAST, 0);
  prv_spend_seconds(600);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MAX, 0);
  prv_spend_seconds(1);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);
  prv_spend_seconds(2);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MAX);
  pbl_test_assert_eq(s_requested.latency, 4);
}

PBL_TEST(responsiveness, period_of_zero_ends_at_once) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN,
                                PBL_BT_RESPONSE_TIME_FOREVER);
  prv_update(0, FAST, 0);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN, 0);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MAX);
  pbl_test_assert_eq(s_requested.latency, 4);

  /* The request can be made again. */
  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN, 60);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);
}

PBL_TEST(responsiveness, gives_up_after_three_requests) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN,
                                PBL_BT_RESPONSE_TIME_FOREVER);
  prv_spend_seconds(60);
  pbl_test_assert_eq(s_num_requests, 3);

  /* Asking for something else starts over. */
  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MAX, 0);
  prv_spend_seconds(3);
  pbl_test_assert_eq(s_num_requests, 4);
}

PBL_TEST(responsiveness, collisions_are_not_attempts) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN,
                                PBL_BT_RESPONSE_TIME_FOREVER);
  for (int i = 0; i < 5; i++) {
    pbl_test_assert_eq(s_num_requests, i + 1);
    prv_update(BLE_HS_HCI_ERR(BLE_ERR_LMP_COLLISION), 0, 0);
    prv_spend_seconds(2);
  }

  prv_update(0, FAST, 0);
  prv_spend_seconds(60);
  pbl_test_assert_eq(s_num_requests, 6);
}

PBL_TEST(responsiveness, asks_again_when_the_central_changes_them) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN,
                                PBL_BT_RESPONSE_TIME_FOREVER);
  prv_update(0, FAST, 0);
  pbl_test_assert_eq(s_num_requests, 1);

  prv_update(0, SLOW, 0);
  pbl_test_assert_eq(s_num_requests, 2);
}

PBL_TEST(responsiveness, no_connection) {
  pbl_bt_responsiveness_request(2, &s_req, PBL_BT_RESPONSE_TIME_MIN, 30);
  pbl_bt_responsiveness_request(BLE_HS_CONN_HANDLE_NONE, &s_req, PBL_BT_RESPONSE_TIME_MIN, 30);
  prv_spend_seconds(5);
  pbl_test_assert_eq(s_num_requests, 0);
}

PBL_TEST(responsiveness, requests_end_with_the_connection) {
  prv_spend_seconds(2);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN,
                                PBL_BT_RESPONSE_TIME_FOREVER);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);

  test_responsiveness__teardown();
  prv_connect();
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MAX);

  pbl_bt_responsiveness_request(CONN_HANDLE, &s_req, PBL_BT_RESPONSE_TIME_MIN, 30);
  pbl_test_assert_eq(pbl_bt_responsiveness_get(CONN_HANDLE), PBL_BT_RESPONSE_TIME_MIN);
}
