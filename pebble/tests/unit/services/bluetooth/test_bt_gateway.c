/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/clients/service_changed.h>
#include <pbl/bluetooth/responsiveness.h>
#include <pbl/pp/transports/gatt.h>

#include <kernel/event_loop.h>
#include <mfg/mfg_serials.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/advertising.h>
#include <pebble/services/bluetooth/gateway.h>
#include <pebble/services/music_ams.h>
#include <pebble/services/notifications/ancs/ancs.h>

// What the clients were told, in order.
static char s_log[512];

static void prv_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void prv_log(const char *fmt, ...) {
  const size_t len = strlen(s_log);
  va_list args;

  if (len != 0) {
    strncat(s_log, " ", sizeof(s_log) - len - 1);
  }
  va_start(args, fmt);
  vsnprintf(&s_log[strlen(s_log)], sizeof(s_log) - strlen(s_log), fmt, args);
  va_end(args);
}

// Callbacks for KernelMain, run when the test drains them.
#define MAX_CALLBACKS 8

static struct {
  CallbackEventCallback cb;
  void *data;
} s_callbacks[MAX_CALLBACKS];
static int s_callback_count;

void launcher_task_add_callback(CallbackEventCallback callback, void *data) {
  pbl_test_assert_lt(s_callback_count, MAX_CALLBACKS);
  s_callbacks[s_callback_count].cb = callback;
  s_callbacks[s_callback_count].data = data;
  s_callback_count++;
}

static void prv_drain(void) {
  for (int i = 0; i < s_callback_count; i++) {
    s_callbacks[i].cb(s_callbacks[i].data);
  }
  s_callback_count = 0;
}

// Phone app session over GATT
static struct pbl_pp_gatt_config s_pp_config;

void pbl_pp_gatt_configure(const struct pbl_pp_gatt_config *config) {
  s_pp_config = *config;
  prv_log("pp_configure");
}

void pbl_pp_gatt_reset_disconnect_counter(void) {
  prv_log("pp_reset_counter");
}

void pbl_pp_gatt_create(void) {
  prv_log("pp_create");
}

void pbl_pp_gatt_destroy(void) {
  prv_log("pp_destroy");
}

void pbl_pp_gatt_discover(uint16_t conn_handle) {
  prv_log("pp_discover(%u)", conn_handle);
}

void pbl_pp_gatt_handle_services_changed(void) {
  prv_log("pp_changed");
}

// ANCS and AMS
void ancs_create(uint16_t conn_handle) {
  prv_log("ancs_create(%u)", conn_handle);
}

void ancs_destroy(void) {
  prv_log("ancs_destroy");
}

void ancs_handle_services_changed(void) {
  prv_log("ancs_changed");
}

void ams_create(uint16_t conn_handle) {
  prv_log("ams_create(%u)", conn_handle);
}

void ams_destroy(void) {
  prv_log("ams_destroy");
}

void ams_handle_services_changed(void) {
  prv_log("ams_changed");
}

// Service Changed client
static struct pbl_bt_service_changed_client *s_sc_client;
static pbl_bt_service_changed_cb_t s_sc_cb;
static int s_sc_ret;

int pbl_bt_service_changed_client_start(struct pbl_bt_service_changed_client *client,
                                        uint16_t conn_handle, pbl_bt_service_changed_cb_t cb) {
  prv_log("sc_start(%u)", conn_handle);
  s_sc_client = client;
  s_sc_cb = cb;
  return s_sc_ret;
}

void pbl_bt_service_changed_client_stop(struct pbl_bt_service_changed_client *client) {
  pbl_test_assert_ptr_eq(client, s_sc_client);
  prv_log("sc_stop");
}

bool pbl_bt_service_changed_client_notify_rx(struct pbl_bt_service_changed_client *client,
                                             uint16_t conn_handle, uint16_t attr_handle,
                                             struct os_mbuf *om) {
  return false;
}

// The phone indicates a change, from the host task.
static void prv_service_changed(void) {
  pbl_test_assert(s_sc_cb != nullptr);
  s_sc_cb(s_sc_client, 0x0001, 0xffff);
}

// Responsiveness
static uint16_t s_resp_handle;
static enum pbl_bt_response_time_state s_resp_state;
static uint16_t s_resp_secs;
static int s_resp_count;

void pbl_bt_responsiveness_request(uint16_t conn_handle, struct pbl_bt_responsiveness_req *req,
                                   enum pbl_bt_response_time_state state,
                                   uint16_t max_period_secs) {
  pbl_test_assert(req != nullptr);
  s_resp_handle = conn_handle;
  s_resp_state = state;
  s_resp_secs = max_period_secs;
  s_resp_count++;
}

// Bonds and advertising
static size_t s_bond_count;
static int s_reconnectable = -1;

size_t pbl_bt_bond_count(void) {
  return s_bond_count;
}

void bt_advertising_set_reconnectable(bool reconnectable) {
  s_reconnectable = reconnectable;
}

const char *mfg_get_serial_number(void) {
  return "Q123456789AB";
}

PBL_TEST_SETUP(bt_gateway) {
  s_log[0] = '\0';
  s_callback_count = 0;
  s_pp_config = (struct pbl_pp_gatt_config){};
  s_sc_ret = 0;
  s_resp_count = 0;
  s_bond_count = 0;
  s_reconnectable = -1;
}

PBL_TEST_TEARDOWN(bt_gateway) {
  // Leave it disconnected for the next test.
  bt_gateway_disconnected();
  prv_drain();
}

PBL_TEST(bt_gateway, init_without_bonds) {
  bt_gateway_init();

  pbl_test_assert_str_eq(s_log, "pp_configure pp_reset_counter");
  pbl_test_assert_str_eq(s_pp_config.serial_number, "Q123456789AB");
  pbl_test_assert(s_pp_config.set_responsiveness == pbl_bt_responsiveness_request);
  // No phone to reconnect.
  pbl_test_assert_eq(s_reconnectable, false);
}

PBL_TEST(bt_gateway, init_with_a_bond) {
  s_bond_count = 1;
  bt_gateway_init();
  pbl_test_assert_eq(s_reconnectable, true);
}

PBL_TEST(bt_gateway, connected) {
  bt_gateway_connected(7);

  // From KernelMain, not from the caller.
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_resp_count, 0);
  prv_drain();

  // Fast while the clients look for their services.
  pbl_test_assert_eq(s_resp_count, 1);
  pbl_test_assert_eq(s_resp_handle, 7);
  pbl_test_assert_eq(s_resp_state, PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_eq(s_resp_secs, 30);

  // The phone app's session first.
  pbl_test_assert_str_eq(s_log,
                         "pp_create pp_discover(7) sc_start(7) ancs_create(7) ams_create(7)");
}

PBL_TEST(bt_gateway, clients_start_without_service_changed) {
  s_sc_ret = -1;
  bt_gateway_connected(7);
  prv_drain();
  pbl_test_assert_str_eq(s_log,
                         "pp_create pp_discover(7) sc_start(7) ancs_create(7) ams_create(7)");
}

PBL_TEST(bt_gateway, disconnected) {
  bt_gateway_connected(7);
  prv_drain();
  s_log[0] = '\0';

  bt_gateway_disconnected();
  pbl_test_assert_str_eq(s_log, "");
  prv_drain();
  pbl_test_assert_str_eq(s_log, "sc_stop pp_destroy ams_destroy ancs_destroy");
}

PBL_TEST(bt_gateway, service_changed_rediscovers) {
  bt_gateway_connected(7);
  prv_drain();
  s_log[0] = '\0';

  prv_service_changed();
  // The indication comes on the host task: the clients are told from KernelMain.
  pbl_test_assert_str_eq(s_log, "");
  prv_drain();
  pbl_test_assert_str_eq(s_log, "pp_changed ancs_changed ams_changed");
}

PBL_TEST(bt_gateway, rediscover) {
  bt_gateway_connected(7);
  prv_drain();
  s_log[0] = '\0';

  bt_gateway_rediscover();
  prv_drain();
  pbl_test_assert_str_eq(s_log, "pp_changed ancs_changed ams_changed");
}

PBL_TEST(bt_gateway, no_rediscovery_once_disconnected) {
  bt_gateway_connected(7);
  prv_drain();

  // An indication that arrives after the disconnection.
  bt_gateway_disconnected();
  prv_service_changed();
  s_log[0] = '\0';
  prv_drain();
  pbl_test_assert_str_eq(s_log, "sc_stop pp_destroy ams_destroy ancs_destroy");

  // Nor without a gateway at all.
  s_log[0] = '\0';
  bt_gateway_rediscover();
  prv_drain();
  pbl_test_assert_str_eq(s_log, "");
}

PBL_TEST(bt_gateway, no_rediscovery_for_a_gateway_that_is_gone) {
  bt_gateway_connected(7);
  prv_drain();
  bt_gateway_disconnected();
  prv_drain();

  // The indication of the old one arrives once the next is queued to connect.
  bt_gateway_connected(8);
  prv_service_changed();
  s_log[0] = '\0';
  prv_drain();

  // The new gateway discovers its services anyway.
  pbl_test_assert_str_eq(s_log,
                         "pp_create pp_discover(8) sc_start(8) ancs_create(8) ams_create(8)");
}
