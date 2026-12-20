/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/adv/adv.h"

#include <string.h>

#include <pbl/bluetooth/adv.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>

#include <fake_work.h>
#include <host/ble_hs.h>
#include <pbl_test.h>

#define SHORT_MS 100
#define LONG_MS  1000

struct pbl_workq pbl_sys_workq;

/* The clock */

static uint64_t s_now;

uint64_t pbl_uptime_ticks(void) {
  return s_now;
}

static void prv_time_passes(uint32_t secs) {
  s_now += (uint64_t)secs * PBL_TICK_HZ;
}

/* The host */

static ble_gap_event_fn *s_listener_fn;
static int s_num_registers;
static bool s_adv_active;
static int s_num_starts;
static int s_num_stops;
static struct ble_gap_adv_params s_params;
static ble_gap_event_fn *s_adv_cb;
static void *s_adv_cb_arg;
static int s_start_rc;
static int s_stop_rc;
static int s_infer_rc;

int ble_gap_event_listener_register(struct ble_gap_event_listener *listener, ble_gap_event_fn *fn,
                                    void *arg) {
  s_num_registers++;
  if (s_listener_fn != nullptr) {
    return BLE_HS_EALREADY;
  }
  s_listener_fn = fn;
  return 0;
}

int ble_hs_id_infer_auto(int privacy, uint8_t *out_addr_type) {
  *out_addr_type = BLE_OWN_ADDR_RANDOM;
  return s_infer_rc;
}

int ble_gap_adv_start(uint8_t own_addr_type, const ble_addr_t *direct_addr, int32_t duration_ms,
                      const struct ble_gap_adv_params *adv_params, ble_gap_event_fn *cb,
                      void *cb_arg) {
  pbl_test_assert_eq(own_addr_type, BLE_OWN_ADDR_RANDOM);
  pbl_test_assert(direct_addr == nullptr);
  pbl_test_assert_eq(duration_ms, BLE_HS_FOREVER);
  if (s_start_rc != 0) {
    return s_start_rc;
  }
  pbl_test_assert(!s_adv_active);
  s_adv_active = true;
  s_params = *adv_params;
  s_adv_cb = cb;
  s_adv_cb_arg = cb_arg;
  s_num_starts++;
  return 0;
}

int ble_gap_adv_active(void) {
  return s_adv_active;
}

int ble_gap_adv_stop(void) {
  s_num_stops++;
  if (s_stop_rc != 0) {
    return s_stop_rc;
  }
  s_adv_active = false;
  return 0;
}

/* The advertisements */

static int s_num_set_data_a;
static int s_num_set_data_b;
static int s_set_data_rc;

static int prv_set_data_a(void) {
  s_num_set_data_a++;
  return s_set_data_rc;
}

static int prv_set_data_b(void) {
  s_num_set_data_b++;
  return 0;
}

static struct pbl_bt_adv s_adv_a = {.set_data = prv_set_data_a, .resume_short_secs = 30};
static struct pbl_bt_adv s_adv_b = {.set_data = prv_set_data_b};
static struct pbl_bt_adv *const s_advs[] = {&s_adv_a, &s_adv_b};

static int s_conn_events;
static int prv_conn_gap_event(struct ble_gap_event *event, void *arg) {
  s_conn_events++;
  return 0;
}

static int s_num_changed;
static const struct pbl_bt_adv *s_changed_adv;
static bool s_changed_short;

static void prv_changed(const struct pbl_bt_adv *adv, bool short_interval) {
  s_num_changed++;
  s_changed_adv = adv;
  s_changed_short = short_interval;
}

static int s_arg;

static const struct pbl_bt_adv_config s_config = {
  .advs = s_advs,
  .num_advs = 2,
  .short_interval_ms = SHORT_MS,
  .long_interval_ms = LONG_MS,
  .churn_threshold = 3,
  .churn_window_secs = 60,
  .gap_event = prv_conn_gap_event,
  .gap_event_arg = &s_arg,
  .changed = prv_changed,
};

static const struct pbl_bt_adv_config s_config_plain = {
  .advs = s_advs,
  .num_advs = 2,
  .short_interval_ms = SHORT_MS,
  .long_interval_ms = LONG_MS,
  .gap_event = prv_conn_gap_event,
};

static struct pbl_delayed_work *prv_work(void) {
  return fake_work_get_next();
}

static void prv_fire_work(void) {
  struct pbl_delayed_work *work = prv_work();

  pbl_test_assert(work != nullptr);
  fake_work_fire(work);
}

static void prv_expect_airing(const struct pbl_bt_adv *adv, bool short_interval) {
  const uint16_t itvl = BLE_GAP_ADV_ITVL_MS(short_interval ? SHORT_MS : LONG_MS);

  pbl_test_assert(s_adv_active);
  pbl_test_assert_eq(s_params.itvl_min, itvl);
  pbl_test_assert_eq(s_params.itvl_max, itvl);
  pbl_test_assert_eq(s_params.conn_mode, BLE_GAP_CONN_MODE_UND);
  pbl_test_assert_eq(s_params.disc_mode, BLE_GAP_DISC_MODE_GEN);
  pbl_test_assert_ptr_eq(s_changed_adv, adv);
  pbl_test_assert_eq(s_changed_short, short_interval);
}

/* The connection the device makes to an accessory, as a central. */
#define CENTRAL_HANDLE 2

bool pbl_bt_gap_is_central(uint16_t conn_handle) {
  return conn_handle == CENTRAL_HANDLE;
}

static void prv_conn_event(uint8_t type, int status, uint16_t handle) {
  struct ble_gap_event event = {.type = type};

  if (type == BLE_GAP_EVENT_CONNECT) {
    event.connect.status = status;
    event.connect.conn_handle = handle;
  } else if (type == BLE_GAP_EVENT_DISCONNECT) {
    event.disconnect.reason = status;
    event.disconnect.conn.conn_handle = handle;
    event.disconnect.conn.role =
        (handle == CENTRAL_HANDLE) ? BLE_GAP_ROLE_MASTER : BLE_GAP_ROLE_SLAVE;
  }
  pbl_test_assert(s_listener_fn != nullptr);
  pbl_test_assert_eq(s_listener_fn(&event, nullptr), 0);
}

static void prv_gap_event(uint8_t type, int status) {
  prv_conn_event(type, status, 1);
}

PBL_TEST_SETUP(bt_adv) {
  s_adv_active = false;
  s_num_starts = 0;
  s_num_stops = 0;
  s_num_registers = 0;
  s_start_rc = 0;
  s_stop_rc = 0;
  s_infer_rc = 0;
  s_set_data_rc = 0;
  s_num_set_data_a = 0;
  s_num_set_data_b = 0;
  s_num_changed = 0;
  s_changed_adv = nullptr;
  s_changed_short = false;
  s_conn_events = 0;
  memset(&s_params, 0, sizeof(s_params));
  /* Past any churn window of an earlier test */
  prv_time_passes(3600);

  pbl_bt_adv_start(&s_config);
}

PBL_TEST_TEARDOWN(bt_adv) {
  pbl_bt_adv_stop();
  fake_work_cleanup();
}

PBL_TEST(bt_adv, nothing_aired_until_enabled) {
  pbl_test_assert_eq(s_num_registers, 1);
  pbl_test_assert(s_listener_fn != nullptr);
  pbl_test_assert_eq(s_num_starts, 0);
  pbl_test_assert(prv_work() == nullptr);
}

PBL_TEST(bt_adv, short_interval_then_long) {
  pbl_bt_adv_enable(&s_adv_a, 10);
  pbl_test_assert_eq(s_num_starts, 1);
  pbl_test_assert_eq(s_num_set_data_a, 1);
  prv_expect_airing(&s_adv_a, true);
  pbl_test_assert_ptr_eq(s_adv_cb, prv_conn_gap_event);
  pbl_test_assert_ptr_eq(s_adv_cb_arg, &s_arg);
  pbl_test_assert_eq(fake_work_timeout_ms(prv_work()), 10000);

  /* Nothing changes before it is due */
  prv_fire_work();
  pbl_test_assert_eq(s_num_starts, 1);

  prv_time_passes(10);
  prv_fire_work();
  pbl_test_assert_eq(s_num_starts, 2);
  pbl_test_assert_eq(s_num_stops, 1);
  prv_expect_airing(&s_adv_a, false);
  pbl_test_assert(prv_work() == nullptr);
}

PBL_TEST(bt_adv, enabling_again_airs_again) {
  pbl_bt_adv_enable(&s_adv_a, 0);
  prv_expect_airing(&s_adv_a, false);
  pbl_test_assert_eq(s_num_changed, 1);

  /* The payloads are set again, at the same interval */
  pbl_bt_adv_enable(&s_adv_a, 0);
  pbl_test_assert_eq(s_num_starts, 2);
  pbl_test_assert_eq(s_num_set_data_a, 2);
  prv_expect_airing(&s_adv_a, false);
}

PBL_TEST(bt_adv, first_enabled_wins) {
  pbl_bt_adv_enable(&s_adv_b, 0);
  prv_expect_airing(&s_adv_b, false);

  pbl_bt_adv_enable(&s_adv_a, 0);
  prv_expect_airing(&s_adv_a, false);
  pbl_test_assert_eq(s_num_set_data_a, 1);

  /* b is back once a is off */
  pbl_bt_adv_disable(&s_adv_a);
  prv_expect_airing(&s_adv_b, false);
  pbl_test_assert_eq(s_num_set_data_b, 2);

  pbl_bt_adv_disable(&s_adv_b);
  pbl_test_assert(!s_adv_active);
  pbl_test_assert(s_changed_adv == nullptr);

  /* Disabling what is off does nothing */
  pbl_bt_adv_disable(&s_adv_b);
  pbl_test_assert_eq(s_num_stops, 3);
}

PBL_TEST(bt_adv, connection_silences) {
  pbl_bt_adv_enable(&s_adv_a, 0);

  /* What is not a connection event is ignored */
  prv_gap_event(BLE_GAP_EVENT_ENC_CHANGE, 0);
  pbl_test_assert(s_adv_active);

  /* The controller ends the advertising itself */
  s_adv_active = false;
  prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);
  pbl_test_assert(s_changed_adv == nullptr);
  pbl_test_assert_eq(s_num_starts, 1);

  /* Enabling while connected airs nothing */
  pbl_bt_adv_enable(&s_adv_b, 0);
  pbl_test_assert_eq(s_num_starts, 1);

  /* Back at the short interval when the connection ends */
  prv_gap_event(BLE_GAP_EVENT_DISCONNECT, BLE_HS_ETIMEOUT);
  pbl_test_assert_eq(s_num_starts, 2);
  prv_expect_airing(&s_adv_a, true);
  pbl_test_assert_eq(fake_work_timeout_ms(prv_work()), 30000);
}

PBL_TEST(bt_adv, central_connections_are_ignored) {
  pbl_bt_adv_enable(&s_adv_a, 0);
  pbl_test_assert_eq(s_num_starts, 1);

  /* Connecting to an accessory leaves the advertising on for the phone */
  prv_conn_event(BLE_GAP_EVENT_CONNECT, 0, CENTRAL_HANDLE);
  pbl_test_assert(s_adv_active);
  pbl_test_assert_ptr_eq(s_changed_adv, &s_adv_a);

  /* The phone connects meanwhile, then the accessory goes: the phone's connection still holds */
  s_adv_active = false;
  prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);
  prv_conn_event(BLE_GAP_EVENT_DISCONNECT, 0, CENTRAL_HANDLE);
  pbl_test_assert(!s_adv_active);
  pbl_test_assert_eq(s_num_starts, 1);

  prv_gap_event(BLE_GAP_EVENT_DISCONNECT, 0);
  pbl_test_assert_eq(s_num_starts, 2);
}

PBL_TEST(bt_adv, failed_connection_airs_again) {
  pbl_bt_adv_enable(&s_adv_b, 0);

  s_adv_active = false;
  prv_gap_event(BLE_GAP_EVENT_CONNECT, BLE_HS_ETIMEOUT);
  pbl_test_assert_eq(s_num_starts, 2);
  prv_expect_airing(&s_adv_b, false);
}

PBL_TEST(bt_adv, churning_connections_keep_the_long_interval) {
  pbl_bt_adv_enable(&s_adv_a, 0);

  for (int i = 0; i < 3; i++) {
    s_adv_active = false;
    prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);
    prv_gap_event(BLE_GAP_EVENT_DISCONNECT, 0);
    prv_expect_airing(&s_adv_a, true);
  }

  s_adv_active = false;
  prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);
  prv_gap_event(BLE_GAP_EVENT_DISCONNECT, 0);
  prv_expect_airing(&s_adv_a, false);

  /* A new window brings it back */
  prv_time_passes(61);
  s_adv_active = false;
  prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);
  prv_gap_event(BLE_GAP_EVENT_DISCONNECT, 0);
  prv_expect_airing(&s_adv_a, true);
}

PBL_TEST(bt_adv, no_churn_threshold) {
  pbl_bt_adv_stop();
  pbl_bt_adv_start(&s_config_plain);
  pbl_test_assert_eq(s_num_registers, 2);

  pbl_bt_adv_enable(&s_adv_a, 0);
  for (int i = 0; i < 5; i++) {
    s_adv_active = false;
    prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);
    prv_gap_event(BLE_GAP_EVENT_DISCONNECT, 0);
    pbl_test_assert(s_adv_active);
    pbl_test_assert_eq(s_params.itvl_min, BLE_GAP_ADV_ITVL_MS(SHORT_MS));
  }
}

PBL_TEST(bt_adv, refused_advertising_is_retried) {
  s_start_rc = BLE_HS_EBUSY;
  pbl_bt_adv_enable(&s_adv_b, 0);
  pbl_test_assert(!s_adv_active);
  pbl_test_assert_eq(s_num_changed, 0);
  pbl_test_assert_eq(fake_work_timeout_ms(prv_work()), 1000);

  s_start_rc = 0;
  prv_fire_work();
  prv_expect_airing(&s_adv_b, false);
  pbl_test_assert(prv_work() == nullptr);
}

PBL_TEST(bt_adv, retry_comes_no_later_than_the_short_interval_ends) {
  s_infer_rc = BLE_HS_ENOADDR;
  pbl_bt_adv_enable(&s_adv_b, 1);
  pbl_test_assert(!s_adv_active);
  pbl_test_assert_eq(fake_work_timeout_ms(prv_work()), 1000);

  s_infer_rc = 0;
  s_set_data_rc = BLE_HS_EMSGSIZE;
  pbl_bt_adv_enable(&s_adv_a, 0);
  pbl_test_assert_eq(s_num_set_data_a, 1);
  pbl_test_assert(!s_adv_active);
  pbl_test_assert_eq(s_num_changed, 0);
}

PBL_TEST(bt_adv, failed_stop_is_logged) {
  pbl_bt_adv_enable(&s_adv_b, 0);

  s_stop_rc = BLE_HS_EUNKNOWN;
  pbl_bt_adv_disable(&s_adv_b);
  pbl_test_assert(s_changed_adv == nullptr);
  s_stop_rc = 0;
}

PBL_TEST(bt_adv, sync_airs_again) {
  pbl_bt_adv_enable(&s_adv_b, 0);
  s_adv_active = false;
  prv_gap_event(BLE_GAP_EVENT_CONNECT, 0);

  /* The controller reset: the connection is gone */
  pbl_bt__adv_handle_sync();
  pbl_test_assert_eq(s_num_starts, 2);
  prv_expect_airing(&s_adv_b, false);
}

PBL_TEST(bt_adv, stopped_does_nothing) {
  pbl_bt_adv_enable(&s_adv_a, 0);
  pbl_bt_adv_stop();
  pbl_test_assert(!s_adv_active);
  pbl_test_assert(!s_adv_a.enabled);

  pbl_bt_adv_enable(&s_adv_a, 0);
  pbl_bt_adv_disable(&s_adv_a);
  pbl_bt__adv_handle_sync();
  prv_gap_event(BLE_GAP_EVENT_DISCONNECT, 0);
  pbl_test_assert_eq(s_num_starts, 1);

  /* A second stop is harmless */
  pbl_bt_adv_stop();
}

PBL_TEST(bt_adv, no_changed_callback) {
  pbl_bt_adv_stop();
  pbl_bt_adv_start(&s_config_plain);

  pbl_bt_adv_enable(&s_adv_b, 0);
  pbl_test_assert(s_adv_active);
  pbl_test_assert_eq(s_num_changed, 0);
}
