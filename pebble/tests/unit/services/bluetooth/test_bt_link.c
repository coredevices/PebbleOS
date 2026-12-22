/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/clients/gap.h>
#include <pbl/bluetooth/gap.h>

#include <fake_sys_work.h>
#include <fake_work.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/bonding.h>
#include <pebble/services/bluetooth/gateway.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/system/reboot_reason.h>
#include <services/gatt/ble_svc_gatt.h>

#define HANDLE         3
#define CHANGED_HANDLE 7

static const ble_addr_t s_phone = {.type = BLE_ADDR_PUBLIC, .val = {1, 2, 3, 4, 5, 6}};
static const ble_addr_t s_other = {.type = BLE_ADDR_PUBLIC, .val = {9, 9, 9, 9, 9, 9}};

// Fake host: one connection, to the phone
////////////////////////////////////////////////////////////////

static struct ble_gap_event_listener *s_listener;
static bool s_conn_present;
static struct ble_gap_conn_desc s_desc;
static bool s_bonded;
static uint16_t s_terminated_handle;
static uint8_t s_terminate_reason;
static int s_terminate_count;
static RebootReasonCode s_reboot_reason;
static unsigned int s_indications;

RebootReasonCode reboot_reason_get_last_reboot_reason(void) {
  return s_reboot_reason;
}

int ble_gatts_find_chr(const ble_uuid_t *svc, const ble_uuid_t *chr, uint16_t *def_handle,
                       uint16_t *val_handle) {
  pbl_test_assert_eq(BLE_UUID16(svc)->value, BLE_GATT_SVC_UUID16);
  pbl_test_assert_eq(BLE_UUID16(chr)->value, BLE_SVC_GATT_CHR_SERVICE_CHANGED_UUID16);
  *val_handle = CHANGED_HANDLE;
  return 0;
}

void ble_svc_gatt_changed(uint16_t start_handle, uint16_t end_handle) {
  pbl_test_assert_eq(start_handle, 1);
  pbl_test_assert_eq(end_handle, 0xffff);
  s_indications++;
}

int ble_gap_event_listener_register(struct ble_gap_event_listener *listener, ble_gap_event_fn *fn,
                                    void *arg) {
  if (s_listener != nullptr) {
    return BLE_HS_EALREADY;
  }
  listener->fn = fn;
  listener->arg = arg;
  s_listener = listener;
  return 0;
}

int ble_gap_conn_find(uint16_t handle, struct ble_gap_conn_desc *out_desc) {
  if (!s_conn_present || handle != s_desc.conn_handle) {
    return BLE_HS_ENOTCONN;
  }
  *out_desc = s_desc;
  return 0;
}

int ble_gap_terminate(uint16_t conn_handle, uint8_t hci_reason) {
  s_terminated_handle = conn_handle;
  s_terminate_reason = hci_reason;
  s_terminate_count++;
  return 0;
}

int pbl_bt_bond_get(const ble_addr_t *addr, struct pbl_bt_bond_info *info) {
  return (s_bonded && ble_addr_cmp(addr, &s_phone) == 0) ? 0 : -ENOENT;
}

static pbl_bt_gapc_name_cb_t s_name_cb;
static uint16_t s_name_handle;
static int s_name_reads;

void pbl_bt_gapc_read_name(uint16_t conn_handle, pbl_bt_gapc_name_cb_t cb) {
  s_name_handle = conn_handle;
  s_name_cb = cb;
  s_name_reads++;
}

static void prv_send(struct ble_gap_event *event) {
  pbl_test_assert(s_listener != nullptr);
  pbl_test_assert_eq(s_listener->fn(event, s_listener->arg), 0);
}

static void prv_connect_status(int status, uint16_t itvl_ms, uint16_t latency) {
  s_conn_present = status == 0;
  s_desc = (struct ble_gap_conn_desc){
    .conn_handle = HANDLE,
    .peer_id_addr = s_phone,
    .conn_itvl = BLE_GAP_CONN_ITVL_MS(itvl_ms),
    .conn_latency = latency,
    .supervision_timeout = 600,
  };
  prv_send(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_CONNECT,
    .connect = {.status = status, .conn_handle = HANDLE},
  });
}

static void prv_connect(void) {
  prv_connect_status(0, 15, 0);
}

static void prv_encrypt(int status) {
  s_desc.sec_state.encrypted = status == 0;
  prv_send(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.status = status, .conn_handle = HANDLE},
  });
}

static void prv_disconnect(uint16_t handle, int reason) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_DISCONNECT,
    .disconnect = {.reason = reason, .conn = s_desc},
  };

  event.disconnect.conn.conn_handle = handle;
  if (handle == s_desc.conn_handle) {
    s_conn_present = false;
  }
  prv_send(&event);
}

static void prv_update(int status, uint16_t itvl_ms, uint16_t latency) {
  if (status == 0) {
    s_desc.conn_itvl = BLE_GAP_CONN_ITVL_MS(itvl_ms);
    s_desc.conn_latency = latency;
  }
  prv_send(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_CONN_UPDATE,
    .conn_update = {.status = status, .conn_handle = HANDLE},
  });
}

// Gateway, bonding and events
////////////////////////////////////////////////////////////////

static int s_gateway_connected;
static uint16_t s_gateway_handle;
static int s_gateway_disconnected;

void bt_gateway_connected(uint16_t conn_handle) {
  s_gateway_connected++;
  s_gateway_handle = conn_handle;
}

void bt_gateway_disconnected(void) {
  s_gateway_disconnected++;
}

static char s_saved_name[64];
static int s_saved_name_count;

void bt_bonding_set_peer_name(const ble_addr_t *addr, const char *name) {
  pbl_test_assert_eq(ble_addr_cmp(addr, &s_phone), 0);
  strncpy(s_saved_name, name, sizeof(s_saved_name) - 1);
  s_saved_name_count++;
}

static int s_connected_events;
static int s_disconnected_events;
static int s_name_events;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  if (chan == &bt_connection_chan) {
    if ((bool)(uintptr_t)data) {
      s_connected_events++;
    } else {
      s_disconnected_events++;
    }
  } else if (chan == &bt_peer_name_chan) {
    s_name_events++;
  } else {
    pbl_test_fail("unexpected channel");
  }
}

static bool s_timers[PBL_ANALYTICS_KEY_COUNT];
static int32_t s_counts[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_timer_start(enum pbl_analytics_key key) {
  s_timers[key] = true;
}

void sys_pbl_analytics_timer_stop(enum pbl_analytics_key key) {
  s_timers[key] = false;
}

void sys_pbl_analytics_add(enum pbl_analytics_key key, int32_t amount) {
  s_counts[key] += amount;
}

#define TIMER(_name) s_timers[PBL_ANALYTICS_KEY(_name)]
#define COUNT(_name) s_counts[PBL_ANALYTICS_KEY(_name)]

PBL_TEST_SETUP(bt_link) {
  s_conn_present = false;
  s_desc = (struct ble_gap_conn_desc){.conn_handle = BLE_HS_CONN_HANDLE_NONE};
  s_bonded = true;
  s_terminate_count = 0;
  s_indications = 0;
  s_reboot_reason = RebootReasonCode_Unknown;
  s_name_cb = nullptr;
  s_name_reads = 0;
  s_gateway_connected = 0;
  s_gateway_disconnected = 0;
  memset(s_saved_name, 0, sizeof(s_saved_name));
  s_saved_name_count = 0;
  s_connected_events = 0;
  s_disconnected_events = 0;
  s_name_events = 0;
  memset(s_timers, 0, sizeof(s_timers));
  memset(s_counts, 0, sizeof(s_counts));

  bt_link_init();
  // Only the first registration holds.
  pbl_test_assert(s_listener != nullptr);
}

PBL_TEST_TEARDOWN(bt_link) {
  fake_work_cleanup();
  fake_sys_work_callbacks_cleanup();
}

PBL_TEST(bt_link, init_leaves_it_disconnected) {
  pbl_test_assert(!bt_link_is_connected());
  pbl_test_assert_eq(bt_link_get_conn_handle(), BLE_HS_CONN_HANDLE_NONE);
}

PBL_TEST(bt_link, connect) {
  prv_connect();

  pbl_test_assert(bt_link_is_connected());
  pbl_test_assert_eq(bt_link_get_conn_handle(), HANDLE);
  pbl_test_assert_eq(s_connected_events, 1);
  // Not the gateway until encrypted with a bond.
  pbl_test_assert_eq(s_gateway_connected, 0);
  pbl_test_assert(TIMER(ble_conn_itvl_min_time_ms));
  pbl_test_assert(TIMER(ble_conn_slave_lat0_time_ms));
}

PBL_TEST(bt_link, failed_connections_are_ignored) {
  prv_connect_status(BLE_ERR_CONN_ESTABLISHMENT, 15, 0);
  pbl_test_assert(!bt_link_is_connected());
  pbl_test_assert_eq(s_connected_events, 0);

  // Gone by the time it is handled.
  s_conn_present = false;
  prv_send(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_CONNECT,
    .connect = {.status = 0, .conn_handle = HANDLE},
  });
  pbl_test_assert(!bt_link_is_connected());
  pbl_test_assert_eq(s_connected_events, 0);
}

PBL_TEST(bt_link, other_events_are_ignored) {
  prv_send(&(struct ble_gap_event){.type = BLE_GAP_EVENT_MTU});
  pbl_test_assert(!bt_link_is_connected());
}

static void prv_subscribe(uint16_t handle, bool enabled) {
  prv_send(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_SUBSCRIBE,
    .subscribe = {
      .conn_handle = HANDLE,
      .attr_handle = handle,
      .prev_indicate = !enabled,
      .cur_indicate = enabled,
    },
  });
}

PBL_TEST(bt_link, service_changed_after_update) {
  prv_connect();
  prv_subscribe(CHANGED_HANDLE, true);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  s_reboot_reason = RebootReasonCode_SoftwareUpdate;
  prv_subscribe(CHANGED_HANDLE + 1, true);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  prv_subscribe(CHANGED_HANDLE, true);
  struct pbl_delayed_work *work = fake_work_get_next();
  pbl_test_assert(work != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(work), 10000);
  pbl_test_assert_eq(s_indications, 0);
  fake_work_fire(work);
  pbl_test_assert_eq(s_indications, 1);

  prv_subscribe(CHANGED_HANDLE, false);
  prv_subscribe(CHANGED_HANDLE, true);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(bt_link, service_changed_does_not_outlive_subscription) {
  s_reboot_reason = RebootReasonCode_SoftwareUpdate;
  prv_connect();
  prv_subscribe(CHANGED_HANDLE, true);
  pbl_test_assert(fake_work_get_next() != nullptr);
  prv_subscribe(CHANGED_HANDLE, false);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  prv_subscribe(CHANGED_HANDLE, true);
  pbl_test_assert(fake_work_get_next() != nullptr);
  prv_disconnect(HANDLE, BLE_ERR_REM_USER_CONN_TERM);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
}

PBL_TEST(bt_link, interval_timers) {
  // Slowest response time.
  prv_connect_status(0, 50, 4);
  pbl_test_assert(TIMER(ble_conn_itvl_mid_time_ms));
  pbl_test_assert(!TIMER(ble_conn_itvl_min_time_ms));
  pbl_test_assert(!TIMER(ble_conn_itvl_other_time_ms));
  pbl_test_assert(!TIMER(ble_conn_slave_lat0_time_ms));

  prv_update(0, 100, 0);
  pbl_test_assert(TIMER(ble_conn_itvl_other_time_ms));
  pbl_test_assert(!TIMER(ble_conn_itvl_mid_time_ms));
  pbl_test_assert(TIMER(ble_conn_slave_lat0_time_ms));
  pbl_test_assert_eq(COUNT(ble_conn_param_update_count), 1);

  prv_update(0, 15, 0);
  pbl_test_assert(TIMER(ble_conn_itvl_min_time_ms));
  pbl_test_assert(!TIMER(ble_conn_itvl_other_time_ms));
  pbl_test_assert_eq(COUNT(ble_conn_param_update_count), 2);

  // A failed update changes nothing.
  prv_update(BLE_HS_ETIMEOUT, 100, 0);
  pbl_test_assert(TIMER(ble_conn_itvl_min_time_ms));
  pbl_test_assert_eq(COUNT(ble_conn_param_update_count), 2);

  // Nor one for a connection that is gone.
  s_conn_present = false;
  prv_update(0, 100, 0);
  pbl_test_assert_eq(COUNT(ble_conn_param_update_count), 2);
}

PBL_TEST(bt_link, encrypted_bonded_link_is_the_gateway) {
  prv_connect();
  prv_encrypt(0);

  pbl_test_assert_eq(s_gateway_connected, 1);
  pbl_test_assert_eq(s_gateway_handle, HANDLE);

  // Once.
  prv_encrypt(0);
  pbl_test_assert_eq(s_gateway_connected, 1);
}

PBL_TEST(bt_link, failed_encryption_is_not_the_gateway) {
  prv_connect();
  prv_encrypt(BLE_HS_ETIMEOUT);
  pbl_test_assert_eq(s_gateway_connected, 0);
}

PBL_TEST(bt_link, unbonded_link_is_not_the_gateway) {
  s_bonded = false;
  prv_connect();
  prv_encrypt(0);
  pbl_test_assert_eq(s_gateway_connected, 0);
}

PBL_TEST(bt_link, encryption_of_another_link_is_ignored) {
  prv_connect();
  s_desc.sec_state.encrypted = true;
  prv_send(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.status = 0, .conn_handle = HANDLE + 1},
  });
  pbl_test_assert_eq(s_gateway_connected, 0);
}

PBL_TEST(bt_link, disconnect_of_the_gateway) {
  prv_connect();
  prv_encrypt(0);

  prv_disconnect(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO));
  pbl_test_assert(!bt_link_is_connected());
  pbl_test_assert_eq(s_disconnected_events, 1);
  pbl_test_assert_eq(s_gateway_disconnected, 1);
  pbl_test_assert_eq(COUNT(ble_disconnect_conn_spvn_tmo_count), 1);
  pbl_test_assert(!TIMER(ble_conn_itvl_min_time_ms));
  pbl_test_assert(!TIMER(ble_conn_slave_lat0_time_ms));
}

PBL_TEST(bt_link, disconnect_of_a_link_that_was_not_the_gateway) {
  s_bonded = false;
  prv_connect();
  prv_encrypt(0);

  prv_disconnect(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_REM_USER_CONN_TERM));
  pbl_test_assert_eq(s_disconnected_events, 1);
  pbl_test_assert_eq(s_gateway_disconnected, 0);
}

PBL_TEST(bt_link, disconnect_of_another_link_is_ignored) {
  prv_connect();
  prv_disconnect(HANDLE + 1, BLE_HS_HCI_ERR(BLE_ERR_REM_USER_CONN_TERM));
  pbl_test_assert(bt_link_is_connected());
  pbl_test_assert_eq(s_disconnected_events, 0);
}

PBL_TEST(bt_link, disconnect_reasons_are_counted) {
  static const struct {
    uint8_t reason;
    enum pbl_analytics_key key;
  } reasons[] = {
    {BLE_ERR_CONN_SPVN_TMO, PBL_ANALYTICS_KEY(ble_disconnect_conn_spvn_tmo_count)},
    {BLE_ERR_REM_USER_CONN_TERM, PBL_ANALYTICS_KEY(ble_disconnect_rem_user_term_count)},
    {BLE_ERR_CONN_TERM_LOCAL, PBL_ANALYTICS_KEY(ble_disconnect_conn_term_local_count)},
    {BLE_ERR_LMP_LL_RSP_TMO, PBL_ANALYTICS_KEY(ble_disconnect_lmp_ll_rsp_tmo_count)},
    {BLE_ERR_CONN_ESTABLISHMENT, PBL_ANALYTICS_KEY(ble_disconnect_conn_establishment_count)},
    {BLE_ERR_AUTH_FAIL, PBL_ANALYTICS_KEY(ble_disconnect_other_count)},
  };

  for (size_t i = 0; i < sizeof(reasons) / sizeof(reasons[0]); i++) {
    memset(s_counts, 0, sizeof(s_counts));
    prv_connect();
    prv_disconnect(HANDLE, BLE_HS_HCI_ERR(reasons[i].reason));
    pbl_test_assert_eq(s_counts[reasons[i].key], 1);
  }
}

PBL_TEST(bt_link, deinit_of_the_gateway) {
  prv_connect();
  prv_encrypt(0);

  bt_link_deinit();
  // Reported now: the stack may not once it stops.
  pbl_test_assert_eq(s_disconnected_events, 1);
  pbl_test_assert_eq(s_gateway_disconnected, 1);
  pbl_test_assert_eq(s_terminate_count, 1);
  pbl_test_assert_eq(s_terminated_handle, HANDLE);
  pbl_test_assert_eq(s_terminate_reason, BLE_ERR_REM_USER_CONN_TERM);

  // The disconnection that follows is not the gateway's again.
  prv_disconnect(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_LOCAL));
  pbl_test_assert_eq(s_gateway_disconnected, 1);
}

PBL_TEST(bt_link, deinit_without_a_link) {
  bt_link_deinit();
  pbl_test_assert_eq(s_disconnected_events, 1);
  pbl_test_assert_eq(s_gateway_disconnected, 0);
  pbl_test_assert_eq(s_terminate_count, 0);
}

PBL_TEST(bt_link, is_connected_to) {
  pbl_test_assert(!bt_link_is_connected_to(&s_phone));

  prv_connect();
  pbl_test_assert(bt_link_is_connected_to(&s_phone));
  pbl_test_assert(!bt_link_is_connected_to(&s_other));
}

PBL_TEST(bt_link, peer_name) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  prv_connect();
  bt_link_read_peer_name();
  pbl_test_assert_eq(s_name_reads, 1);
  pbl_test_assert_eq(s_name_handle, HANDLE);

  s_name_cb(HANDLE, "Phone");
  bt_link_copy_peer_name(name, sizeof(name));
  pbl_test_assert_str_eq(name, "Phone");

  // Saved with the bond off the host task.
  pbl_test_assert_eq(s_saved_name_count, 0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_saved_name_count, 1);
  pbl_test_assert_str_eq(s_saved_name, "Phone");
  pbl_test_assert_eq(s_name_events, 1);

  // The same name again changes nothing.
  s_name_cb(HANDLE, "Phone");
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);

  // Forgotten on disconnecting.
  prv_disconnect(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_REM_USER_CONN_TERM));
  bt_link_copy_peer_name(name, sizeof(name));
  pbl_test_assert_str_eq(name, "");
}

PBL_TEST(bt_link, peer_name_is_cut_to_fit) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  char small[6];

  prv_connect();
  bt_link_read_peer_name();
  s_name_cb(HANDLE, "A phone with a very long name");

  bt_link_copy_peer_name(name, sizeof(name));
  pbl_test_assert_eq(strlen(name), PBL_BT_DEVICE_NAME_BUFFER_SIZE - 1);
  bt_link_copy_peer_name(small, sizeof(small));
  pbl_test_assert_str_eq(small, "A pho");
}

PBL_TEST(bt_link, peer_name_of_another_link_is_ignored) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  prv_connect();
  bt_link_read_peer_name();
  s_name_cb(HANDLE + 1, "Other");

  bt_link_copy_peer_name(name, sizeof(name));
  pbl_test_assert_str_eq(name, "");
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
}

PBL_TEST(bt_link, peer_name_of_an_unbonded_peer_is_not_saved) {
  s_bonded = false;
  prv_connect();
  bt_link_read_peer_name();
  s_name_cb(HANDLE, "Stranger");

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_saved_name_count, 0);
  pbl_test_assert_eq(s_name_events, 0);
}

PBL_TEST(bt_link, no_peer_name_without_a_link) {
  bt_link_read_peer_name();
  pbl_test_assert_eq(s_name_reads, 0);
}

PBL_TEST(bt_link, bond_added_makes_the_gateway) {
  s_bonded = false;
  prv_connect();
  prv_encrypt(0);
  pbl_test_assert_eq(s_gateway_connected, 0);

  s_bonded = true;
  bt_link_handle_bond_added();
  pbl_test_assert_eq(s_gateway_connected, 1);
  // And it learns the phone's name.
  pbl_test_assert_eq(s_name_reads, 1);
}

PBL_TEST(bt_link, bond_deleted_drops_the_gateway) {
  prv_connect();
  prv_encrypt(0);

  s_bonded = false;
  bt_link_handle_bond_deleted();
  pbl_test_assert_eq(s_gateway_disconnected, 1);
  pbl_test_assert_eq(s_terminate_count, 1);
  pbl_test_assert_eq(s_terminated_handle, HANDLE);

  // The disconnection that follows is no longer the gateway's.
  prv_disconnect(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_LOCAL));
  pbl_test_assert_eq(s_gateway_disconnected, 1);
}

PBL_TEST(bt_link, deleting_another_bond_keeps_the_gateway) {
  prv_connect();
  prv_encrypt(0);

  bt_link_handle_bond_deleted();
  pbl_test_assert_eq(s_gateway_disconnected, 0);
  pbl_test_assert_eq(s_terminate_count, 0);
}
