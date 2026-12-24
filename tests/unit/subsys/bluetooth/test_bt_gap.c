/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/clients/gap.h>
#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/pairability.h>
#include <pbl/bluetooth/pairing_confirm.h>

#include <host/ble_hs.h>
#include <host/ble_sm.h>
#include <pbl_test.h>

#define HANDLE_BONDED  1
#define HANDLE_NEW     2
#define HANDLE_GONE    3
#define HANDLE_CENTRAL 4

static const ble_addr_t s_bonded = {BLE_ADDR_PUBLIC, {1, 1, 1, 1, 1, 1}};
static const ble_addr_t s_new = {BLE_ADDR_PUBLIC, {2, 2, 2, 2, 2, 2}};

/* The host */

int ble_gap_conn_find(uint16_t handle, struct ble_gap_conn_desc *out_desc) {
  memset(out_desc, 0, sizeof(*out_desc));
  out_desc->conn_handle = handle;
  out_desc->role = BLE_GAP_ROLE_SLAVE;
  switch (handle) {
    case HANDLE_BONDED:
      out_desc->peer_id_addr = s_bonded;
      return 0;
    case HANDLE_NEW:
      out_desc->peer_id_addr = s_new;
      return 0;
    case HANDLE_CENTRAL:
      /* An accessory the device connected to: unbonded, as a new phone would be. */
      out_desc->peer_id_addr = s_new;
      out_desc->role = BLE_GAP_ROLE_MASTER;
      return 0;
    default:
      return BLE_HS_ENOTCONN;
  }
}

static ble_gap_event_fn *s_listener_fn;
static int s_num_registers;
static int s_num_unregisters;

int ble_gap_event_listener_register(struct ble_gap_event_listener *listener, ble_gap_event_fn *fn,
                                    void *arg) {
  if (s_listener_fn != nullptr) {
    return BLE_HS_EALREADY;
  }
  s_listener_fn = fn;
  s_num_registers++;
  return 0;
}

int ble_gap_event_listener_unregister(struct ble_gap_event_listener *listener) {
  if (s_listener_fn == nullptr) {
    return BLE_HS_ENOENT;
  }
  s_listener_fn = nullptr;
  s_num_unregisters++;
  return 0;
}

static ble_addr_t s_deleted_peer;
static int s_num_deleted_peers;

int ble_store_util_delete_peer(const ble_addr_t *peer_id_addr) {
  s_deleted_peer = *peer_id_addr;
  s_num_deleted_peers++;
  return 0;
}

static uint16_t s_injected_handle;
static struct ble_sm_io s_injected;
static int s_num_injected;

int ble_sm_inject_io(uint16_t conn_handle, struct ble_sm_io *pkey) {
  s_injected_handle = conn_handle;
  s_injected = *pkey;
  s_num_injected++;
  return 0;
}

/* The bonds and the GAP client */

int pbl_bt_bond_get(const ble_addr_t *addr, struct pbl_bt_bond_info *info) {
  return (ble_addr_cmp(addr, &s_bonded) == 0) ? 0 : -ENOENT;
}

static pbl_bt_gapc_name_cb_t s_name_cb;
static uint16_t s_name_handle;
static int s_num_name_reads;

void pbl_bt_gapc_read_name(uint16_t conn_handle, pbl_bt_gapc_name_cb_t cb) {
  s_name_cb = cb;
  s_name_handle = conn_handle;
  s_num_name_reads++;
}

/* The pairing listeners */

static int s_num_requests;
static uint16_t s_request_handle;
static char s_request_name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
static bool s_request_has_name;
static char s_request_token[8];
static int s_num_completed;
static uint16_t s_completed_handle;
static bool s_completed_success;

static void prv_request(uint16_t conn_handle, const char *device_name,
                        const char *confirmation_token) {
  s_num_requests++;
  s_request_handle = conn_handle;
  s_request_has_name = device_name != nullptr;
  if (device_name != nullptr) {
    strncpy(s_request_name, device_name, sizeof(s_request_name) - 1);
  }
  strncpy(s_request_token, confirmation_token, sizeof(s_request_token) - 1);
}

static void prv_completed(uint16_t conn_handle, bool success) {
  s_num_completed++;
  s_completed_handle = conn_handle;
  s_completed_success = success;
}

PBL_BT_PAIRING_LISTENER_DEFINE(test, .request = prv_request, .completed = prv_completed);
PBL_BT_PAIRING_LISTENER_DEFINE(test_none);

static int prv_event(struct ble_gap_event *event) {
  return pbl_bt_gap_event_handler(event, nullptr);
}

static void prv_connect(uint16_t handle, int status) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_CONNECT,
    .connect = {.status = status, .conn_handle = handle},
  };

  pbl_test_assert_eq(prv_event(&event), 0);
}

static void prv_passkey(uint16_t handle, uint8_t action, uint32_t numcmp) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_PASSKEY_ACTION,
    .passkey = {.conn_handle = handle, .params = {.action = action, .numcmp = numcmp}},
  };

  pbl_test_assert_eq(prv_event(&event), 0);
}

static void prv_pairing_complete(uint16_t handle, int status) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_PAIRING_COMPLETE,
    .pairing_complete = {.conn_handle = handle, .status = status},
  };

  pbl_test_assert_eq(prv_event(&event), 0);
}

static void prv_disconnect(uint16_t handle) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_DISCONNECT,
    .disconnect = {.reason = BLE_HS_ETIMEOUT, .conn = {.conn_handle = handle}},
  };

  pbl_test_assert(s_listener_fn != nullptr);
  pbl_test_assert_eq(s_listener_fn(&event, nullptr), 0);
}

static int prv_pairing_request(uint16_t handle) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_PAIRING_REQUEST,
    .pairing_request = {.conn_handle = handle},
  };

  return prv_event(&event);
}

PBL_TEST_SETUP(bt_gap) {
  s_num_registers = 0;
  s_num_unregisters = 0;
  s_num_deleted_peers = 0;
  s_num_injected = 0;
  s_name_cb = nullptr;
  s_num_name_reads = 0;
  s_num_requests = 0;
  s_request_has_name = false;
  memset(s_request_name, 0, sizeof(s_request_name));
  memset(s_request_token, 0, sizeof(s_request_token));
  s_num_completed = 0;
  pbl_bt_pairability_set_enabled(false);
}

PBL_TEST_TEARDOWN(bt_gap) {
  /* Ends any pairing a test left running */
  if (s_listener_fn != nullptr) {
    prv_pairing_complete(HANDLE_BONDED, 0);
    prv_pairing_complete(HANDLE_NEW, 0);
  }
}

PBL_TEST(bt_gap, unbonded_peer_name_is_read) {
  prv_connect(HANDLE_NEW, 0);
  pbl_test_assert_eq(s_num_name_reads, 1);
  pbl_test_assert_eq(s_name_handle, HANDLE_NEW);

  s_name_cb(HANDLE_NEW, "Phone of someone with a long name");
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 42);
  pbl_test_assert_eq(s_num_requests, 1);
  pbl_test_assert_eq(s_request_handle, HANDLE_NEW);
  pbl_test_assert(s_request_has_name);
  pbl_test_assert_str_eq(s_request_name, "Phone of someone wi");
  pbl_test_assert_str_eq(s_request_token, "000042");
}

PBL_TEST(bt_gap, bonded_peer_name_is_not_read) {
  prv_connect(HANDLE_BONDED, 0);
  pbl_test_assert_eq(s_num_name_reads, 0);

  /* No name to show */
  prv_passkey(HANDLE_BONDED, BLE_SM_IOACT_NUMCMP, 123456);
  pbl_test_assert(!s_request_has_name);
  pbl_test_assert_str_eq(s_request_token, "123456");
}

PBL_TEST(bt_gap, peer_name_stays_with_its_connection) {
  prv_connect(HANDLE_NEW, 0);
  prv_connect(HANDLE_BONDED, 0);
  pbl_test_assert_eq(s_num_name_reads, 1);

  /* The name read on the first connection ends after the second connected */
  s_name_cb(HANDLE_NEW, "Phone");
  prv_passkey(HANDLE_BONDED, BLE_SM_IOACT_NUMCMP, 1);
  pbl_test_assert_eq(s_request_handle, HANDLE_BONDED);
  pbl_test_assert(!s_request_has_name);
  prv_pairing_complete(HANDLE_BONDED, 0);

  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 2);
  pbl_test_assert_eq(s_request_handle, HANDLE_NEW);
  pbl_test_assert(s_request_has_name);
  pbl_test_assert_str_eq(s_request_name, "Phone");
}

PBL_TEST(bt_gap, name_of_another_connection_is_ignored) {
  prv_connect(HANDLE_NEW, 0);
  s_name_cb(HANDLE_BONDED, "Other");
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 3);
  pbl_test_assert(!s_request_has_name);
}

PBL_TEST(bt_gap, failed_or_gone_connection_is_ignored) {
  prv_connect(HANDLE_NEW, BLE_HS_ETIMEOUT);
  prv_connect(HANDLE_GONE, 0);
  pbl_test_assert_eq(s_num_name_reads, 0);
}

PBL_TEST(bt_gap, central_connection_name_is_not_read) {
  prv_connect(HANDLE_CENTRAL, 0);
  pbl_test_assert_eq(s_num_name_reads, 0);
}

PBL_TEST(bt_gap, is_central_tells_the_role) {
  pbl_test_assert(pbl_bt_gap_is_central(HANDLE_CENTRAL));
  pbl_test_assert(!pbl_bt_gap_is_central(HANDLE_NEW));
  pbl_test_assert(!pbl_bt_gap_is_central(HANDLE_BONDED));
  pbl_test_assert(!pbl_bt_gap_is_central(HANDLE_GONE));
}

PBL_TEST(bt_gap, other_passkey_actions_show_zero) {
  prv_connect(HANDLE_NEW, 0);
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_DISP, 999);
  pbl_test_assert_str_eq(s_request_token, "000000");
}

PBL_TEST(bt_gap, pairing_completes) {
  prv_connect(HANDLE_NEW, 0);
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 1);

  /* Another connection's pairing is not this one */
  prv_pairing_complete(HANDLE_BONDED, 0);
  pbl_test_assert_eq(s_num_completed, 0);

  prv_pairing_complete(HANDLE_NEW, 0);
  pbl_test_assert_eq(s_num_completed, 1);
  pbl_test_assert_eq(s_completed_handle, HANDLE_NEW);
  pbl_test_assert(s_completed_success);

  /* Reported once */
  prv_pairing_complete(HANDLE_NEW, 0);
  pbl_test_assert_eq(s_num_completed, 1);
}

PBL_TEST(bt_gap, pairing_fails) {
  prv_connect(HANDLE_NEW, 0);
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 1);
  prv_pairing_complete(HANDLE_NEW, BLE_HS_SM_US_ERR(BLE_SM_ERR_NUMCMP));
  pbl_test_assert_eq(s_num_completed, 1);
  pbl_test_assert(!s_completed_success);
}

PBL_TEST(bt_gap, disconnection_ends_the_pairing) {
  prv_connect(HANDLE_NEW, 0);
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 1);
  pbl_test_assert(s_listener_fn != nullptr);

  /* The listener is registered anew, to run first */
  prv_passkey(HANDLE_NEW, BLE_SM_IOACT_NUMCMP, 2);
  pbl_test_assert_ge(s_num_unregisters, 1);

  prv_disconnect(HANDLE_BONDED);
  pbl_test_assert_eq(s_num_completed, 0);

  prv_disconnect(HANDLE_NEW);
  pbl_test_assert_eq(s_num_completed, 1);
  pbl_test_assert_eq(s_completed_handle, HANDLE_NEW);
  pbl_test_assert(!s_completed_success);

  /* Other events are not for it */
  struct ble_gap_event event = {.type = BLE_GAP_EVENT_ENC_CHANGE};
  pbl_test_assert_eq(s_listener_fn(&event, nullptr), 0);
}

PBL_TEST(bt_gap, pairing_request_when_pairable) {
  pbl_bt_pairability_set_enabled(true);
  pbl_test_assert_eq(prv_pairing_request(HANDLE_NEW), 0);
  pbl_test_assert_eq(prv_pairing_request(HANDLE_GONE), 0);
}

PBL_TEST(bt_gap, pairing_request_when_not_pairable) {
  pbl_test_assert_eq(prv_pairing_request(HANDLE_NEW), BLE_SM_ERR_PAIR_NOT_SUPP);
  pbl_test_assert_eq(prv_pairing_request(HANDLE_GONE), BLE_SM_ERR_UNSPECIFIED);
  /* A bonded peer may pair again */
  pbl_test_assert_eq(prv_pairing_request(HANDLE_BONDED), 0);
}

PBL_TEST(bt_gap, repeat_pairing) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_REPEAT_PAIRING,
    .repeat_pairing = {.conn_handle = HANDLE_BONDED},
  };

#if MYNEWT_VAL(BLE_SM_SC_ONLY) && (MYNEWT_VAL(BLE_SM_IO_CAP) == BLE_HS_IO_DISPLAY_YESNO)
  pbl_test_assert_eq(prv_event(&event), BLE_GAP_REPEAT_PAIRING_RETRY);
  pbl_test_assert_eq(s_num_deleted_peers, 1);
  pbl_test_assert_eq(ble_addr_cmp(&s_deleted_peer, &s_bonded), 0);

  event.repeat_pairing.conn_handle = HANDLE_GONE;
  pbl_test_assert_eq(prv_event(&event), BLE_HS_ENOTCONN);
  pbl_test_assert_eq(s_num_deleted_peers, 1);
#else
  pbl_test_assert_eq(prv_event(&event), BLE_GAP_REPEAT_PAIRING_IGNORE);
  pbl_test_assert_eq(s_num_deleted_peers, 0);
#endif
}

PBL_TEST(bt_gap, conn_update_takes_the_peer_params) {
  struct ble_gap_upd_params peer =
      {.itvl_min = 6, .itvl_max = 12, .latency = 4, .supervision_timeout = 500};
  struct ble_gap_upd_params self = {};
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_CONN_UPDATE_REQ,
    .conn_update_req = {.conn_handle = HANDLE_BONDED, .peer_params = &peer, .self_params = &self},
  };

  pbl_test_assert_eq(prv_event(&event), 0);
  pbl_test_assert_mem_eq(&self, &peer, sizeof(peer));
}

PBL_TEST(bt_gap, other_events_are_ignored) {
  struct ble_gap_event event = {.type = BLE_GAP_EVENT_MTU};

  pbl_test_assert_eq(prv_event(&event), 0);
}

PBL_TEST(bt_gap, pairing_confirm_injects_the_answer) {
  pbl_bt_pairing_confirm(HANDLE_NEW, true);
  pbl_test_assert_eq(s_num_injected, 1);
  pbl_test_assert_eq(s_injected_handle, HANDLE_NEW);
  pbl_test_assert_eq(s_injected.action, BLE_SM_IOACT_NUMCMP);
  pbl_test_assert(s_injected.numcmp_accept);

  pbl_bt_pairing_confirm(HANDLE_BONDED, false);
  pbl_test_assert_eq(s_injected_handle, HANDLE_BONDED);
  pbl_test_assert(!s_injected.numcmp_accept);
}
