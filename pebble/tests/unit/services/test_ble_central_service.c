/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/central.h>
#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/ble_central.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_mutex.h>
#include <fake_pbl_malloc.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <stubs_logging.h>

#define QUEUE CONFIG_SERVICE_BLE_CENTRAL_QUEUE_SIZE
#define HDR   sizeof(BLECentralEventRecord)

static uint64_t s_now;

uint64_t pbl_uptime_ms(void) {
  return s_now;
}

static int s_num_publishes;
static void *s_last_datum;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_test_assert(chan == &ble_central_chan);
  s_num_publishes++;
  s_last_datum = data;
}

// The process and its grant
////////////////////////////////////////////////////////////////

static const Uuid s_uuid = {0x1a, 0x2b, 0x3c, 0x4d, 0x5e, 0x6f, 0x70, 0x81,
                            0x92, 0xa3, 0xb4, 0xc5, 0xd6, 0xe7, 0xf8, 0x09};
static PebbleProcessMd s_md;
static bool s_granted;
static int s_num_grant_checks;
/* A grant withdrawn while the central connects. */
static bool s_revoke_while_connecting;

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return &s_md;
}

const PebbleProcessMd *worker_manager_get_current_worker_md(void) {
  return &s_md;
}

bool app_db_bluetooth_granted(const Uuid *uuid) {
  pbl_test_assert(uuid_equal(uuid, &s_uuid));
  s_num_grant_checks++;
  return s_granted;
}

// The central
////////////////////////////////////////////////////////////////

static struct pbl_bt_central_client *s_clients[2];
/* Whose client is added next, and the client of each process. */
static PebbleTask s_opening;
static struct pbl_bt_central_client *s_by_task[NumPebbleTask];
static int s_num_releases;
static int s_rc;
static uint32_t s_next_id;
static struct pbl_bt_central_scan_params s_scan;
static ble_addr_t s_addr;
static uint32_t s_timeout;
static ble_uuid_any_t s_svc;
static ble_uuid_any_t s_chrs[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS];
static uint8_t s_num_chrs;
static uint16_t s_handle;
static uint16_t s_value;
static bool s_with_rsp;
static uint8_t s_data[PBL_BT_CENTRAL_MAX_WRITE_LEN];
static uint16_t s_len;
/* Some answers come at once, on the caller's thread. */
static bool s_answer_at_once;

static void prv_central_entered(void) {
  /* The central may answer at once: the service must not hold its lock. */
  pbl_test_assert(fake_mutex_all_unlocked());
}

static void prv_emit(struct pbl_bt_central_client *client, struct pbl_bt_central_event ev) {
  if (client != nullptr && client->active) {
    client->fn(client, &ev);
  }
}

bool pbl_bt_central_is_supported(void) {
  return true;
}

int pbl_bt_central_client_add(struct pbl_bt_central_client *client) {
  prv_central_entered();
  for (size_t i = 0; i < 2; i++) {
    if (s_clients[i] == nullptr) {
      s_clients[i] = client;
      s_by_task[s_opening] = client;
      client->active = true;
      return 0;
    }
  }
  return -ENOMEM;
}

static int s_num_stops;

void pbl_bt_central_client_stop(struct pbl_bt_central_client *client) {
  prv_central_entered();
  s_num_stops++;
}

void pbl_bt_central_client_release(struct pbl_bt_central_client *client) {
  prv_central_entered();
  s_num_releases++;
  client->active = false;
  for (size_t i = 0; i < 2; i++) {
    if (s_clients[i] == client) {
      s_clients[i] = nullptr;
    }
  }
}

int pbl_bt_central_scan_start(struct pbl_bt_central_client *client,
                              const struct pbl_bt_central_scan_params *params) {
  prv_central_entered();
  s_scan = *params;
  return s_rc;
}

int pbl_bt_central_scan_stop(struct pbl_bt_central_client *client) {
  prv_central_entered();
  if (s_rc == 0) {
    prv_emit(client, (struct pbl_bt_central_event){.type = PBL_BT_CENTRAL_EVENT_SCAN_STOPPED});
  }
  return s_rc;
}

int pbl_bt_central_connect(struct pbl_bt_central_client *client, const ble_addr_t *addr,
                           uint32_t timeout_ms, enum pbl_bt_central_conn_priority priority,
                           uint32_t *conn) {
  prv_central_entered();
  s_addr = *addr;
  s_timeout = timeout_ms;
  if (s_rc == 0) {
    *conn = ++s_next_id;
  }
  if (s_revoke_while_connecting) {
    ble_central_service_handle_permission_changed(&s_uuid, false);
  }
  return s_rc;
}

int pbl_bt_central_disconnect(struct pbl_bt_central_client *client, uint32_t conn) {
  prv_central_entered();
  if (s_rc == 0 && s_answer_at_once) {
    prv_emit(client, (struct pbl_bt_central_event){
                       .type = PBL_BT_CENTRAL_EVENT_CONNECTED,
                       .conn = conn,
                       .status = -ECANCELED,
                     });
  }
  return s_rc;
}

int pbl_bt_central_set_priority(struct pbl_bt_central_client *client, uint32_t conn,
                                enum pbl_bt_central_conn_priority priority) {
  prv_central_entered();
  return s_rc;
}

int pbl_bt_central_discover(struct pbl_bt_central_client *client, uint32_t conn,
                            const ble_uuid_any_t *svc_uuid, const ble_uuid_any_t *chr_uuids,
                            uint8_t num_chrs) {
  prv_central_entered();
  s_svc = *svc_uuid;
  memcpy(s_chrs, chr_uuids, num_chrs * sizeof(chr_uuids[0]));
  s_num_chrs = num_chrs;
  return s_rc;
}

int pbl_bt_central_read(struct pbl_bt_central_client *client, uint32_t conn, uint16_t handle) {
  prv_central_entered();
  s_handle = handle;
  return s_rc;
}

int pbl_bt_central_write(struct pbl_bt_central_client *client, uint32_t conn, uint16_t handle,
                         const void *data, uint16_t len, bool with_rsp) {
  prv_central_entered();
  s_handle = handle;
  memcpy(s_data, data, len);
  s_len = len;
  s_with_rsp = with_rsp;
  return s_rc;
}

int pbl_bt_central_subscribe(struct pbl_bt_central_client *client, uint32_t conn,
                             uint16_t cccd_handle, uint16_t value) {
  prv_central_entered();
  s_handle = cccd_handle;
  s_value = value;
  return s_rc;
}

uint16_t pbl_bt_central_get_mtu(struct pbl_bt_central_client *client, uint32_t conn) {
  prv_central_entered();
  return (conn == 1U) ? 247U : 0U;
}

// Helpers
////////////////////////////////////////////////////////////////

static struct pbl_bt_central_client *prv_client(PebbleTask task) {
  return s_by_task[task];
}

static BLECentralResult prv_open(PebbleTask task) {
  s_opening = task;
  return ble_central_service_open(task);
}

static void prv_notify(PebbleTask task, uint32_t conn, uint16_t handle, uint16_t len) {
  static uint8_t data[BLE_CENTRAL_MAX_VALUE_LEN];

  for (uint16_t i = 0; i < len; i++) {
    data[i] = (uint8_t)i;
  }
  prv_emit(prv_client(task), (struct pbl_bt_central_event){
                               .type = PBL_BT_CENTRAL_EVENT_NOTIFIED,
                               .conn = conn,
                               .value = {.handle = handle, .data = data, .len = len},
                             });
}

static void prv_answer(PebbleTask task, enum pbl_bt_central_event_type type, uint32_t conn,
                       int status) {
  prv_emit(prv_client(task), (struct pbl_bt_central_event){
                               .type = type,
                               .conn = conn,
                               .status = status,
                               .value = {.handle = 0x21},
                             });
}

static union {
  BLECentralEventRecord rec;
  uint8_t bytes[BLE_CENTRAL_MAX_RECORD_SIZE];
} s_out;

static size_t prv_pop(PebbleTask task, uint32_t *dropped) {
  uint32_t ignored;

  return ble_central_service_pop_event(task, s_out.bytes, sizeof(s_out.bytes),
                                       (dropped != nullptr) ? dropped : &ignored);
}

static int prv_drain(PebbleTask task) {
  int n = 0;

  while (prv_pop(task, nullptr) != 0U) {
    n++;
  }
  return n;
}

static BLECentralResult prv_connect(PebbleTask task, BLEConnection *conn) {
  const BLEAddress addr = {.octets = {1, 2, 3, 4, 5, 6}, .is_random = true};

  return ble_central_service_connect(task, &addr, 0, BLECentralPriorityBalanced, conn);
}

PBL_TEST_SETUP(ble_central_service) {
  s_now = 1000;
  s_num_publishes = 0;
  s_last_datum = nullptr;
  s_clients[0] = s_clients[1] = nullptr;
  memset(s_by_task, 0, sizeof(s_by_task));
  s_num_releases = 0;
  s_rc = 0;
  s_next_id = 0;
  s_answer_at_once = false;
  s_md = (PebbleProcessMd){.uuid = s_uuid, .process_storage = ProcessStorageFlash};
  s_granted = true;
  s_num_grant_checks = 0;
  s_revoke_while_connecting = false;
  s_num_stops = 0;
  fake_mutex_reset(false);

  pbl_test_assert_eq(prv_open(PebbleTask_App), BLECentralResultOk);
}

PBL_TEST_TEARDOWN(ble_central_service) {
  ble_central_service_process_cleanup(PebbleTask_App);
  ble_central_service_process_cleanup(PebbleTask_Worker);
  fake_mutex_assert_all_unlocked();
  fake_pbl_malloc_check_net_allocs();
}

// Opening
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central_service, opens_once_per_process) {
  pbl_test_assert(ble_central_service_is_supported());
  pbl_test_assert(prv_client(PebbleTask_App) != nullptr);
  pbl_test_assert_eq(prv_open(PebbleTask_App), BLECentralResultOk);
  pbl_test_assert(s_clients[1] == nullptr);

  pbl_test_assert_eq(prv_open(PebbleTask_Worker), BLECentralResultOk);
  pbl_test_assert(prv_client(PebbleTask_Worker) != nullptr);
  pbl_test_assert_eq(prv_open(PebbleTask_Main), BLECentralResultErrorInvalidArgs);
}

// The grant
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central_service, built_in_apps_need_no_grant) {
  BLEConnection conn;

  ble_central_service_process_cleanup(PebbleTask_App);
  s_md.process_storage = ProcessStorageBuiltin;
  s_granted = false;
  s_num_grant_checks = 0;
  pbl_test_assert_eq(prv_open(PebbleTask_App), BLECentralResultOk);
  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultOk);
  pbl_test_assert_eq(s_num_grant_checks, 0);

  ble_central_service_handle_permission_changed(&s_uuid, false);
  pbl_test_assert_eq(s_num_stops, 0);
}

PBL_TEST(ble_central_service, apps_without_the_grant_are_refused) {
  ble_central_service_process_cleanup(PebbleTask_App);
  s_granted = false;
  pbl_test_assert_eq(prv_open(PebbleTask_App), BLECentralResultErrorPermissionDenied);
  pbl_test_assert(s_clients[0] == nullptr);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), 0);

  s_granted = true;
  pbl_test_assert_eq(prv_open(PebbleTask_App), BLECentralResultOk);
}

PBL_TEST(ble_central_service, scanning_and_connecting_ask_again) {
  const BLECentralScanRequest req = {0};
  BLEConnection conn = 7;

  s_granted = false;
  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req),
                     BLECentralResultErrorPermissionDenied);
  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultErrorPermissionDenied);
  pbl_test_assert_eq(conn, 0);
  /* What is under way goes on, until the phone says it was withdrawn */
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, 1, 3), BLECentralResultOk);

  /* Nothing was kept for the answers that will not come */
  s_granted = true;
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, 1, 3), BLECentralResultOk);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_READ, 1, -ENOTCONN);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_READ, 1, -ENOTCONN);
  pbl_test_assert_eq(prv_drain(PebbleTask_App), 2);
}

PBL_TEST(ble_central_service, withdrawing_stops_what_runs) {
  static const Uuid other = {1};

  pbl_test_assert_eq(prv_open(PebbleTask_Worker), BLECentralResultOk);

  ble_central_service_handle_permission_changed(&s_uuid, true);
  ble_central_service_handle_permission_changed(&other, false);
  pbl_test_assert_eq(s_num_stops, 0);

  /* The app and its worker */
  ble_central_service_handle_permission_changed(&s_uuid, false);
  pbl_test_assert_eq(s_num_stops, 2);

  /* Every app's, as the app DB is flushed */
  ble_central_service_handle_permission_changed(nullptr, false);
  pbl_test_assert_eq(s_num_stops, 4);
}

PBL_TEST(ble_central_service, withdrawing_while_connecting_stops_it) {
  BLEConnection conn;

  s_revoke_while_connecting = true;
  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultOk);
  /* Once as it was withdrawn, once as the connection it raced with started */
  pbl_test_assert_eq(s_num_stops, 2);
}

PBL_TEST(ble_central_service, nothing_works_unopened) {
  BLEConnection conn = 7;

  pbl_test_assert_eq(prv_connect(PebbleTask_Worker, &conn), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(conn, 0);
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_Worker, 1, 3),
                     BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_service_scan_stop(PebbleTask_Worker),
                     BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_service_get_mtu(PebbleTask_Worker, 1), 0);
  pbl_test_assert_eq(prv_pop(PebbleTask_Worker, nullptr), 0);
}

PBL_TEST(ble_central_service, cleanup_releases_and_drops_what_follows) {
  struct pbl_bt_central_client *client = prv_client(PebbleTask_App);

  prv_notify(PebbleTask_App, 1, 3, 4);
  ble_central_service_process_cleanup(PebbleTask_App);
  pbl_test_assert_eq(s_num_releases, 1);
  pbl_test_assert(client->fn != nullptr);

  /* The central may still be telling an event as it is released. */
  client->active = true;
  prv_emit(client, (struct pbl_bt_central_event){.type = PBL_BT_CENTRAL_EVENT_DISCONNECTED});
  client->active = false;
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), 0);

  ble_central_service_process_cleanup(PebbleTask_App);
  pbl_test_assert_eq(s_num_releases, 1);
}

// Events
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central_service, events_are_queued_in_order) {
  BLEConnection conn;

  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultOk);
  pbl_test_assert_eq(conn, 1);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_CONNECTED, conn, 0);
  prv_notify(PebbleTask_App, conn, 0x22, 5);

  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.type, BLECentralEventConnected);
  pbl_test_assert_eq(s_out.rec.conn, conn);
  pbl_test_assert_eq(s_out.rec.result, BLECentralResultOk);

  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR + 5);
  pbl_test_assert_eq(s_out.rec.type, BLECentralEventNotified);
  pbl_test_assert_eq(s_out.rec.handle, 0x22);
  pbl_test_assert_eq(s_out.rec.data_len, 5);
  pbl_test_assert_eq(s_out.bytes[HDR + 4], 4);

  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), 0);
}

PBL_TEST(ble_central_service, scan_reports_carry_the_advertisement) {
  static const uint8_t adv[] = {2, 1, 6, 3, 3, 0x0D, 0x18};

  prv_emit(prv_client(PebbleTask_App), (struct pbl_bt_central_event){
                                         .type = PBL_BT_CENTRAL_EVENT_SCAN_REPORT,
                                         .scan = {
                                           .addr = {BLE_ADDR_RANDOM, {1, 2, 3, 4, 5, 0xC6}},
                                           .rssi = -60,
                                           .connectable = true,
                                           .data = adv,
                                           .len = sizeof(adv)
                                         },
                                       });

  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR + sizeof(adv));
  pbl_test_assert_eq(s_out.rec.type, BLECentralEventScanReport);
  pbl_test_assert_eq(s_out.rec.rssi, -60);
  pbl_test_assert(s_out.rec.addr.is_random);
  pbl_test_assert_eq(s_out.rec.addr.octets[5], 0xC6);
  pbl_test_assert_eq(s_out.rec.flags, BLE_CENTRAL_EVENT_FLAG_CONNECTABLE);
  pbl_test_assert_eq(memcmp(&s_out.bytes[HDR], adv, sizeof(adv)), 0);
}

PBL_TEST(ble_central_service, records_wrap_around) {
  for (int round = 0; round < 20; round++) {
    prv_notify(PebbleTask_App, 1, 3, 100);
    prv_notify(PebbleTask_App, 1, 3, 37);
    pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR + 100);
    pbl_test_assert_eq(s_out.bytes[HDR + 99], 99);
    pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR + 37);
    pbl_test_assert_eq(s_out.rec.data_len, 37);
    pbl_test_assert_eq(s_out.bytes[HDR + 36], 36);
  }
}

PBL_TEST(ble_central_service, the_process_is_told_once_until_it_drains) {
  prv_notify(PebbleTask_App, 1, 3, 4);
  prv_notify(PebbleTask_App, 1, 3, 4);
  pbl_test_assert_eq(s_num_publishes, 1);
  pbl_test_assert_eq((PebbleTask)(uintptr_t)s_last_datum, PebbleTask_App);

  pbl_test_assert_eq(prv_drain(PebbleTask_App), 2);
  prv_notify(PebbleTask_App, 1, 3, 4);
  pbl_test_assert_eq(s_num_publishes, 2);
}

PBL_TEST(ble_central_service, a_lost_notification_is_made_up_for) {
  prv_notify(PebbleTask_App, 1, 3, 4);
  s_now += 999;
  prv_notify(PebbleTask_App, 1, 3, 4);
  pbl_test_assert_eq(s_num_publishes, 1);
  s_now += 1;
  prv_notify(PebbleTask_App, 1, 3, 4);
  pbl_test_assert_eq(s_num_publishes, 2);
}

PBL_TEST(ble_central_service, processes_have_queues_of_their_own) {
  pbl_test_assert_eq(prv_open(PebbleTask_Worker), BLECentralResultOk);
  prv_notify(PebbleTask_Worker, 1, 3, 4);
  pbl_test_assert_eq((PebbleTask)(uintptr_t)s_last_datum, PebbleTask_Worker);

  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), 0);
  pbl_test_assert_eq(prv_pop(PebbleTask_Worker, nullptr), HDR + 4);
}

PBL_TEST(ble_central_service, values_are_capped) {
  static uint8_t big[300];

  prv_emit(prv_client(PebbleTask_App), (struct pbl_bt_central_event){
                                         .type = PBL_BT_CENTRAL_EVENT_NOTIFIED,
                                         .conn = 1,
                                         .value = {.handle = 3, .data = big, .len = sizeof(big)},
                                       });
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), BLE_CENTRAL_MAX_RECORD_SIZE);
}

PBL_TEST(ble_central_service, a_small_buffer_takes_nothing) {
  uint32_t dropped;

  prv_notify(PebbleTask_App, 1, 3, 4);
  pbl_test_assert_eq(ble_central_service_pop_event(PebbleTask_App, s_out.bytes, HDR + 10, &dropped),
                     0);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR + 4);
}

// Room for answers
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central_service, notifications_that_do_not_fit_are_dropped) {
  uint32_t dropped = 0;
  int n = 0;

  for (int i = 0; i < 100; i++) {
    prv_notify(PebbleTask_App, 1, 3, 100);
  }
  while (prv_pop(PebbleTask_App, &dropped) != 0U) {
    pbl_test_assert(n == 0 || dropped == 0);
    if (n == 0) {
      pbl_test_assert_eq(dropped, 100 - QUEUE / (HDR + 100));
    }
    n++;
  }
  pbl_test_assert_eq(n, QUEUE / (HDR + 100));
}

PBL_TEST(ble_central_service, answers_are_never_dropped) {
  BLEConnection conn;

  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultOk);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_CONNECTED, conn, 0);
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, conn, 3), BLECentralResultOk);
  pbl_test_assert_eq(ble_central_service_write(PebbleTask_App, conn, 3, "a", 1, true),
                     BLECentralResultOk);

  /* The accessory floods the queue. */
  for (int i = 0; i < 100; i++) {
    prv_notify(PebbleTask_App, conn, 3, 20);
  }

  static uint8_t value[BLE_CENTRAL_MAX_VALUE_LEN];
  prv_emit(prv_client(PebbleTask_App),
           (struct pbl_bt_central_event){
             .type = PBL_BT_CENTRAL_EVENT_READ,
             .conn = conn,
             .value = {.handle = 3, .data = value, .len = sizeof(value)},
           });
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_WRITTEN, conn, 0);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_DISCONNECTED, conn, 0);

  bool read = false;
  bool written = false;
  bool disconnected = false;
  while (prv_pop(PebbleTask_App, nullptr) != 0U) {
    read = read || (s_out.rec.type == BLECentralEventRead &&
                    s_out.rec.data_len == BLE_CENTRAL_MAX_VALUE_LEN);
    written = written || s_out.rec.type == BLECentralEventWritten;
    disconnected = disconnected || s_out.rec.type == BLECentralEventDisconnected;
  }
  pbl_test_assert(read);
  pbl_test_assert(written);
  pbl_test_assert(disconnected);
}

PBL_TEST(ble_central_service, apps_learn_why_a_connection_went) {
  prv_emit(prv_client(PebbleTask_App), (struct pbl_bt_central_event){
                                         .type = PBL_BT_CENTRAL_EVENT_DISCONNECTED,
                                         .conn = 1,
                                         .reason = BLE_HS_HCI_ERR(BLE_ERR_CONN_ESTABLISHMENT),
                                       });
  prv_emit(prv_client(PebbleTask_App), (struct pbl_bt_central_event){
                                         .type = PBL_BT_CENTRAL_EVENT_DISCONNECTED,
                                         .conn = 2,
                                         .reason = BLE_HS_ENOTCONN,
                                       });

  pbl_test_assert(prv_pop(PebbleTask_App, nullptr) != 0U);
  pbl_test_assert_eq(s_out.rec.result, 0x3E);
  pbl_test_assert(prv_pop(PebbleTask_App, nullptr) != 0U);
  /* Not one of Bluetooth's */
  pbl_test_assert_eq(s_out.rec.result, 0U);
}

PBL_TEST(ble_central_service, requests_wait_for_room) {
  int n = 0;

  while (ble_central_service_read(PebbleTask_App, 1, 3) == BLECentralResultOk) {
    n++;
  }
  pbl_test_assert_eq(n, QUEUE / (HDR + BLE_CENTRAL_MAX_VALUE_LEN));
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, 1, 3), BLECentralResultErrorBusy);

  /* Answered with all the room it had, then taken: there is room again. */
  static uint8_t value[BLE_CENTRAL_MAX_VALUE_LEN];
  prv_emit(prv_client(PebbleTask_App),
           (struct pbl_bt_central_event){
             .type = PBL_BT_CENTRAL_EVENT_READ,
             .conn = 1,
             .value = {.handle = 3, .data = value, .len = sizeof(value)},
           });
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, 1, 3), BLECentralResultErrorBusy);
  pbl_test_assert_eq(prv_drain(PebbleTask_App), 1);
  pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, 1, 3), BLECentralResultOk);
}

PBL_TEST(ble_central_service, refused_requests_give_their_room_back) {
  int n = 0;

  s_rc = -ENOTCONN;
  for (int i = 0; i < 50; i++) {
    pbl_test_assert_eq(ble_central_service_read(PebbleTask_App, 1, 3),
                       BLECentralResultErrorNotConnected);
  }
  s_rc = 0;
  while (ble_central_service_read(PebbleTask_App, 1, 3) == BLECentralResultOk) {
    n++;
  }
  pbl_test_assert_eq(n, QUEUE / (HDR + BLE_CENTRAL_MAX_VALUE_LEN));
}

PBL_TEST(ble_central_service, a_failed_connection_frees_both_answers) {
  BLEConnection conn;
  int n = 0;

  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultOk);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_CONNECTED, conn, -ETIMEDOUT);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.result, BLECentralResultErrorTimeout);

  while (ble_central_service_read(PebbleTask_App, 1, 3) == BLECentralResultOk) {
    n++;
  }
  pbl_test_assert_eq(n, QUEUE / (HDR + BLE_CENTRAL_MAX_VALUE_LEN));
}

PBL_TEST(ble_central_service, answers_at_once_do_not_deadlock) {
  BLEConnection conn;

  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultOk);
  s_answer_at_once = true;
  pbl_test_assert_eq(ble_central_service_disconnect(PebbleTask_App, conn), BLECentralResultOk);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.type, BLECentralEventConnected);
  pbl_test_assert_eq(s_out.rec.result, BLECentralResultErrorCancelled);
}

// Scanning
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central_service, scan_filters_are_converted) {
  const BLECentralScanRequest req = {
    .uuids =
        {BLE_SIG_UUID(0x180D),
         UuidMake(0x00, 0x00, 0xFE, 0xED, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0x80, 0x5F,
                  0x9B, 0x34, 0xFB),
         UuidMake(0x12, 0x34, 0x56, 0x78, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0x80, 0x5F,
                  0x9B, 0x34, 0xFB),
         UuidMake(0x6E, 0x40, 0x00, 0x01, 0xB5, 0xA3, 0xF3, 0x93, 0xE0, 0xA9, 0xE5, 0x0E, 0x24,
                  0xDC, 0xCA, 0x9E)},
    .num_uuids = 4,
    .name_prefix = "Polar",
    .active = true,
    .duration_ms = 5000,
  };

  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req), BLECentralResultOk);
  pbl_test_assert_eq(s_scan.num_uuids, 4);
  pbl_test_assert_eq(s_scan.uuids[0].u.type, BLE_UUID_TYPE_16);
  pbl_test_assert_eq(s_scan.uuids[0].u16.value, 0x180D);
  pbl_test_assert_eq(s_scan.uuids[1].u.type, BLE_UUID_TYPE_16);
  pbl_test_assert_eq(s_scan.uuids[1].u16.value, 0xFEED);
  pbl_test_assert_eq(s_scan.uuids[2].u.type, BLE_UUID_TYPE_32);
  pbl_test_assert_eq(s_scan.uuids[2].u32.value, 0x12345678);
  pbl_test_assert_eq(s_scan.uuids[3].u.type, BLE_UUID_TYPE_128);
  pbl_test_assert_eq(s_scan.uuids[3].u128.value[0], 0x9E);
  pbl_test_assert_eq(s_scan.uuids[3].u128.value[15], 0x6E);
  pbl_test_assert_eq(strcmp(s_scan.name_prefix, "Polar"), 0);
  pbl_test_assert(s_scan.active);
  pbl_test_assert_eq(s_scan.duration_ms, 5000);
}

PBL_TEST(ble_central_service, bad_scan_filters_are_refused) {
  BLECentralScanRequest req = {.num_uuids = 5};

  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req),
                     BLECentralResultErrorInvalidArgs);
  req.num_uuids = 0;
  memset(req.name_prefix, 'a', sizeof(req.name_prefix));
  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req),
                     BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central_service, scan_errors_are_told_apart) {
  const BLECentralScanRequest req = {};

  s_rc = -ENOTCONN;
  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req),
                     BLECentralResultErrorBluetoothOff);
  s_rc = -EBUSY;
  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req),
                     BLECentralResultErrorBusy);
}

PBL_TEST(ble_central_service, a_scan_stops_once) {
  const BLECentralScanRequest req = {};

  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req), BLECentralResultOk);
  /* Replacing the scan keeps its room. */
  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req), BLECentralResultOk);
  pbl_test_assert_eq(ble_central_service_scan_stop(PebbleTask_App), BLECentralResultOk);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.type, BLECentralEventScanStopped);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), 0);

  s_rc = -EALREADY;
  pbl_test_assert_eq(ble_central_service_scan_stop(PebbleTask_App),
                     BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central_service, a_scan_that_runs_out_times_out) {
  const BLECentralScanRequest req = {};

  pbl_test_assert_eq(ble_central_service_scan_start(PebbleTask_App, &req), BLECentralResultOk);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_SCAN_STOPPED, 0, -ETIMEDOUT);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.result, BLECentralResultErrorTimeout);
}

// Requests
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central_service, connect_passes_the_address) {
  const BLEAddress addr = {.octets = {6, 5, 4, 3, 2, 1}};
  BLEConnection conn;

  pbl_test_assert_eq(
      ble_central_service_connect(PebbleTask_App, &addr, 3000, BLECentralPriorityHigh, &conn),
      BLECentralResultOk);
  pbl_test_assert_eq(s_addr.type, BLE_ADDR_PUBLIC);
  pbl_test_assert_eq(s_addr.val[0], 6);
  pbl_test_assert_eq(s_timeout, 3000);

  pbl_test_assert_eq(ble_central_service_connect(PebbleTask_App, &addr, 0, 3, &conn),
                     BLECentralResultErrorInvalidArgs);
  s_rc = -ENOMEM;
  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultErrorNoResources);
  s_rc = -ENOTCONN;
  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultErrorBluetoothOff);
  s_rc = -EALREADY;
  pbl_test_assert_eq(prv_connect(PebbleTask_App, &conn), BLECentralResultErrorBusy);
  pbl_test_assert_eq(conn, 0);
}

PBL_TEST(ble_central_service, discover_converts_uuids) {
  const Uuid svc = BLE_SIG_UUID(0x180D);
  const Uuid chrs[] = {BLE_SIG_UUID(0x2A37), BLE_SIG_UUID(0x2A38)};

  pbl_test_assert_eq(ble_central_service_discover(PebbleTask_App, 1, &svc, chrs, 2),
                     BLECentralResultOk);
  pbl_test_assert_eq(s_svc.u16.value, 0x180D);
  pbl_test_assert_eq(s_num_chrs, 2);
  pbl_test_assert_eq(s_chrs[1].u16.value, 0x2A38);
  pbl_test_assert_eq(ble_central_service_discover(PebbleTask_App, 1, &svc, chrs, 0),
                     BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central_service, discovered_characteristics_are_copied) {
  struct pbl_bt_central_chr chrs[2] = {
    {.val_handle = 0x12, .cccd_handle = 0x13, .properties = 0x10},
    {.val_handle = 0x15, .properties = 0x02},
  };
  const BLECharacteristic *out = (const BLECharacteristic *)&s_out.bytes[HDR];

  prv_emit(prv_client(PebbleTask_App), (struct pbl_bt_central_event){
                                         .type = PBL_BT_CENTRAL_EVENT_DISCOVERED,
                                         .conn = 1,
                                         .disc = {.chrs = chrs, .num_chrs = 2},
                                       });
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR + 2 * sizeof(BLECharacteristic));
  pbl_test_assert_eq(out[0].value_handle, 0x12);
  pbl_test_assert_eq(out[0].cccd_handle, 0x13);
  pbl_test_assert_eq(out[0].properties, 0x10);
  pbl_test_assert_eq(out[1].value_handle, 0x15);
}

PBL_TEST(ble_central_service, writes_and_subscriptions_pass_through) {
  pbl_test_assert_eq(ble_central_service_write(PebbleTask_App, 1, 0x21, "hi", 2, false),
                     BLECentralResultOk);
  pbl_test_assert_eq(s_handle, 0x21);
  pbl_test_assert_eq(s_len, 2);
  pbl_test_assert(!s_with_rsp);

  pbl_test_assert_eq(ble_central_service_subscribe(PebbleTask_App, 1, 0x13, 1), BLECentralResultOk);
  pbl_test_assert_eq(s_handle, 0x13);
  pbl_test_assert_eq(s_value, 1);
  pbl_test_assert_eq(ble_central_service_get_mtu(PebbleTask_App, 1), 247);
}

PBL_TEST(ble_central_service, att_errors_are_kept) {
  pbl_test_assert_eq(ble_central_service_write(PebbleTask_App, 1, 0x21, "hi", 2, true),
                     BLECentralResultOk);
  prv_answer(PebbleTask_App, PBL_BT_CENTRAL_EVENT_WRITTEN, 1, BLE_ATT_ERR_WRITE_NOT_PERMITTED);
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.result,
                     BLECentralResultAttErrorBase + BLE_ATT_ERR_WRITE_NOT_PERMITTED);
  pbl_test_assert_eq(s_out.rec.handle, 0x21);
}

PBL_TEST(ble_central_service, the_mtu_is_told) {
  prv_emit(prv_client(PebbleTask_App),
           (struct pbl_bt_central_event){.type = PBL_BT_CENTRAL_EVENT_MTU, .conn = 1, .mtu = 185});
  pbl_test_assert_eq(prv_pop(PebbleTask_App, nullptr), HDR);
  pbl_test_assert_eq(s_out.rec.type, BLECentralEventMtu);
  pbl_test_assert_eq(s_out.rec.result, 185);
}
