/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/applib/ble_central.h>
#include <pebble/applib/ble_central_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/ble_central.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <stubs_logging.h>

// The process
////////////////////////////////////////////////////////////////

struct pbl_wire_channel ble_central_chan;

static PebbleTask s_task;
static BLECentralState s_app_state;
static BLECentralState s_worker_state;
static struct pbl_wire_subscriber *s_subscriber;

PebbleTask pebble_task_get_current(void) {
  return s_task;
}

BLECentralState *app_state_get_ble_central_state(void) {
  return &s_app_state;
}

BLECentralState *worker_state_get_ble_central_state(void) {
  return &s_worker_state;
}

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert(subscriber->chan == &ble_central_chan);
  s_subscriber = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  /* The last process to subscribe is the one events are delivered to. */
  if (subscriber == s_subscriber) {
    s_subscriber = nullptr;
  }
}

// The syscalls
////////////////////////////////////////////////////////////////

#define MAX_QUEUED 8

static bool s_supported;
static bool s_open;
static int s_num_closes;
static uint32_t s_rc;
static BLECentralScanRequest s_req;
static uint32_t s_handle;
static uint32_t s_value;
static uint32_t s_len;
static bool s_with_rsp;
static uint32_t s_num_chrs;

static struct {
  uint8_t bytes[BLE_CENTRAL_MAX_RECORD_SIZE];
  size_t len;
} s_queue[MAX_QUEUED];
static int s_head;
static int s_tail;
static uint32_t s_dropped;

bool sys_ble_central_is_supported(void) {
  return s_supported;
}

uint32_t sys_ble_central_open(void) {
  if (!s_supported) {
    return BLECentralResultErrorNotSupported;
  }
  s_open = true;
  return BLECentralResultOk;
}

void sys_ble_central_close(void) {
  s_open = false;
  s_num_closes++;
}

uint32_t sys_ble_central_scan_start(const BLECentralScanRequest *req) {
  s_req = *req;
  return s_rc;
}

uint32_t sys_ble_central_scan_stop(void) {
  return s_rc;
}

uint32_t sys_ble_central_connect(const BLEAddress *addr, uint32_t timeout_ms, uint32_t priority,
                                 BLEConnection *conn) {
  *conn = (s_rc == BLECentralResultOk) ? 42U : 0U;
  return s_rc;
}

uint32_t sys_ble_central_disconnect(BLEConnection conn) {
  return s_rc;
}

uint32_t sys_ble_central_set_priority(BLEConnection conn, uint32_t priority) {
  return s_rc;
}

uint32_t sys_ble_central_discover(BLEConnection conn, const Uuid *service, const Uuid *chrs,
                                  uint32_t num_chrs) {
  s_num_chrs = num_chrs;
  return s_rc;
}

uint32_t sys_ble_central_read(BLEConnection conn, uint32_t handle) {
  s_handle = handle;
  return s_rc;
}

uint32_t sys_ble_central_write(BLEConnection conn, uint32_t handle, const void *data, uint32_t len,
                               bool with_rsp) {
  s_handle = handle;
  s_len = len;
  s_with_rsp = with_rsp;
  return s_rc;
}

uint32_t sys_ble_central_subscribe(BLEConnection conn, uint32_t cccd_handle, uint32_t value) {
  s_handle = cccd_handle;
  s_value = value;
  return s_rc;
}

uint32_t sys_ble_central_get_mtu(BLEConnection conn) {
  return 185U;
}

uint32_t sys_ble_central_pop_event(void *buf, uint32_t size, uint32_t *dropped) {
  *dropped = s_dropped;
  s_dropped = 0U;
  if (!s_open || s_head == s_tail) {
    return 0U;
  }
  pbl_test_assert(size >= BLE_CENTRAL_MAX_RECORD_SIZE);
  const size_t len = s_queue[s_head % MAX_QUEUED].len;
  memcpy(buf, s_queue[s_head % MAX_QUEUED].bytes, len);
  s_head++;
  return (uint32_t)len;
}

static void prv_queue(BLECentralEventRecord rec, const void *data, uint16_t len) {
  pbl_test_assert(s_tail - s_head < MAX_QUEUED);
  rec.data_len = len;
  rec.size = (uint16_t)(sizeof(rec) + len);
  memcpy(s_queue[s_tail % MAX_QUEUED].bytes, &rec, sizeof(rec));
  if (len != 0U) {
    memcpy(&s_queue[s_tail % MAX_QUEUED].bytes[sizeof(rec)], data, len);
  }
  s_queue[s_tail % MAX_QUEUED].len = rec.size;
  s_tail++;
}

static void prv_deliver(PebbleTask task) {
  pbl_test_assert(s_subscriber != nullptr);
  s_subscriber->fn((void *)(uintptr_t)task, s_subscriber->context);
}

// The handlers
////////////////////////////////////////////////////////////////

static int s_num_calls;
static char s_calls[16][16];
static BLEScanReport s_report;
static uint8_t s_report_data[32];
static BLECentralResult s_result;
static BLEConnection s_conn;
static uint16_t s_got_handle;
static uint16_t s_got_len;
static uint8_t s_got_data[BLE_CENTRAL_MAX_VALUE_LEN];
static BLECharacteristic s_chrs[BLE_DISCOVER_MAX_CHARACTERISTICS];
static uint8_t s_got_num_chrs;
static void *s_context;
static bool s_release_in_handler;

static void prv_call(const char *name, void *context) {
  pbl_test_assert(s_num_calls < 16);
  strncpy(s_calls[s_num_calls++], name, sizeof(s_calls[0]) - 1U);
  s_context = context;
  if (s_release_in_handler) {
    ble_central_release();
  }
}

static void prv_scan_report(const BLEScanReport *report, void *context) {
  s_report = *report;
  memcpy(s_report_data, report->data, report->data_length);
  prv_call("report", context);
}

static void prv_scan_stopped(BLECentralResult result, void *context) {
  s_result = result;
  prv_call("stopped", context);
}

static void prv_connected(BLEConnection conn, BLECentralResult result, void *context) {
  s_conn = conn;
  s_result = result;
  prv_call("connected", context);
}

static uint8_t s_reason;

static void prv_disconnected(BLEConnection conn, uint8_t reason, void *context) {
  s_conn = conn;
  s_reason = reason;
  prv_call("disconnected", context);
}

static void prv_discovered(BLEConnection conn, BLECentralResult result,
                           const BLECharacteristic *chrs, uint8_t num, void *context) {
  s_result = result;
  memcpy(s_chrs, chrs, num * sizeof(chrs[0]));
  s_got_num_chrs = num;
  prv_call("discovered", context);
}

static void prv_read(BLEConnection conn, uint16_t handle, BLECentralResult result,
                     const uint8_t *data, uint16_t length, void *context) {
  s_result = result;
  s_got_handle = handle;
  s_got_len = length;
  memcpy(s_got_data, data, length);
  prv_call("read", context);
}

static void prv_written(BLEConnection conn, uint16_t handle, BLECentralResult result,
                        void *context) {
  s_result = result;
  s_got_handle = handle;
  prv_call("written", context);
}

static void prv_subscribed(BLEConnection conn, uint16_t handle, BLECentralResult result,
                           void *context) {
  s_result = result;
  s_got_handle = handle;
  prv_call("subscribed", context);
}

static void prv_notified(BLEConnection conn, uint16_t handle, const uint8_t *data, uint16_t length,
                         void *context) {
  s_got_handle = handle;
  s_got_len = length;
  memcpy(s_got_data, data, length);
  prv_call("notified", context);
}

static void prv_mtu_changed(BLEConnection conn, uint16_t mtu, void *context) {
  s_got_len = mtu;
  prv_call("mtu", context);
}

static const BLECentralHandlers s_handlers = {
  .scan_report = prv_scan_report,
  .scan_stopped = prv_scan_stopped,
  .connected = prv_connected,
  .disconnected = prv_disconnected,
  .discovered = prv_discovered,
  .read = prv_read,
  .written = prv_written,
  .subscribed = prv_subscribed,
  .notified = prv_notified,
  .mtu_changed = prv_mtu_changed,
};

static int s_ctx_marker;

PBL_TEST_SETUP(ble_central) {
  s_task = PebbleTask_App;
  ble_central_state_init(&s_app_state);
  ble_central_state_init(&s_worker_state);
  s_subscriber = nullptr;
  s_supported = true;
  s_open = false;
  s_num_closes = 0;
  s_rc = BLECentralResultOk;
  s_head = s_tail = 0;
  s_dropped = 0;
  s_num_calls = 0;
  s_release_in_handler = false;
  memset(s_calls, 0, sizeof(s_calls));

  pbl_test_assert_eq(ble_central_set_handlers(s_handlers, &s_ctx_marker), BLECentralResultOk);
}

PBL_TEST_TEARDOWN(ble_central) {
  s_task = PebbleTask_App;
  ble_central_release();
  s_task = PebbleTask_Worker;
  ble_central_release();
}

// Opening
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central, opening_subscribes) {
  pbl_test_assert(ble_central_is_supported());
  pbl_test_assert(s_open);
  pbl_test_assert(s_subscriber == &s_app_state.session->subscriber);

  /* Setting the handlers again only replaces them. */
  pbl_test_assert_eq(ble_central_set_handlers((BLECentralHandlers){}, nullptr), BLECentralResultOk);
  ble_central_release();
  pbl_test_assert(!s_open);
  pbl_test_assert(s_subscriber == nullptr);
  pbl_test_assert_eq(s_num_closes, 1);
  ble_central_release();
  pbl_test_assert_eq(s_num_closes, 1);
}

PBL_TEST(ble_central, unsupported_watches_say_so) {
  ble_central_release();
  s_supported = false;
  pbl_test_assert(!ble_central_is_supported());
  pbl_test_assert_eq(ble_central_set_handlers(s_handlers, nullptr),
                     BLECentralResultErrorNotSupported);
  pbl_test_assert(s_subscriber == nullptr);
}

PBL_TEST(ble_central, nothing_works_before_opening) {
  const BLEAddress addr = {};
  BLEConnection conn = 9;

  ble_central_release();
  pbl_test_assert_eq(ble_central_scan_start(&(BLEScanFilter){}), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_connect(&addr, 0, BLECentralPriorityHigh, &conn),
                     BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(conn, 0);
  pbl_test_assert_eq(ble_central_read(1, 3), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_get_mtu(1), 0);
}

PBL_TEST(ble_central, workers_have_their_own_state) {
  s_task = PebbleTask_Worker;
  pbl_test_assert_eq(ble_central_set_handlers(s_handlers, nullptr), BLECentralResultOk);
  pbl_test_assert(s_subscriber == &s_worker_state.session->subscriber);
  pbl_test_assert(s_app_state.session != nullptr);
  pbl_test_assert(s_worker_state.session != nullptr);
}

// Events
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central, events_reach_their_handlers) {
  static const uint8_t adv[] = {2, 1, 6};
  static const uint8_t value[] = {0x16, 72};
  const BLECharacteristic chrs[2] = {{.value_handle = 0x12, .cccd_handle = 0x13}, {}};

  prv_queue(
      (BLECentralEventRecord){
        .type = BLECentralEventScanReport,
        .flags = BLE_CENTRAL_EVENT_FLAG_CONNECTABLE,
        .addr = {.octets = {1, 2, 3, 4, 5, 6}, .is_random = true},
        .rssi = -70
      },
      adv, sizeof(adv));
  prv_queue(
      (BLECentralEventRecord){
        .type = BLECentralEventScanStopped,
        .result = BLECentralResultErrorTimeout
      },
      nullptr, 0);
  prv_queue((BLECentralEventRecord){.type = BLECentralEventConnected, .conn = 42}, nullptr, 0);
  prv_queue((BLECentralEventRecord){.type = BLECentralEventMtu, .conn = 42, .result = 185}, nullptr,
            0);
  prv_queue((BLECentralEventRecord){.type = BLECentralEventDiscovered, .conn = 42}, chrs,
            sizeof(chrs));
  prv_queue((BLECentralEventRecord){.type = BLECentralEventNotified, .conn = 42, .handle = 0x12},
            value, sizeof(value));
  prv_queue(
      (BLECentralEventRecord){
        .type = BLECentralEventWritten,
        .conn = 42,
        .handle = 0x30,
        .result = BLECentralResultAttErrorBase + 3
      },
      nullptr, 0);
  prv_queue(
      (BLECentralEventRecord){.type = BLECentralEventDisconnected, .conn = 42, .result = 0x13},
      nullptr, 0);

  prv_deliver(PebbleTask_App);

  pbl_test_assert_eq(s_num_calls, 8);
  pbl_test_assert_eq(strcmp(s_calls[0], "report"), 0);
  pbl_test_assert_eq(strcmp(s_calls[1], "stopped"), 0);
  pbl_test_assert_eq(strcmp(s_calls[2], "connected"), 0);
  pbl_test_assert_eq(strcmp(s_calls[3], "mtu"), 0);
  pbl_test_assert_eq(strcmp(s_calls[4], "discovered"), 0);
  pbl_test_assert_eq(strcmp(s_calls[5], "notified"), 0);
  pbl_test_assert_eq(strcmp(s_calls[6], "written"), 0);
  pbl_test_assert_eq(strcmp(s_calls[7], "disconnected"), 0);
  pbl_test_assert_eq(s_reason, 0x13);
  pbl_test_assert(s_context == &s_ctx_marker);

  pbl_test_assert(s_report.connectable);
  pbl_test_assert(!s_report.scan_response);
  pbl_test_assert(s_report.address.is_random);
  pbl_test_assert_eq(s_report.rssi, -70);
  pbl_test_assert_eq(s_report.data_length, sizeof(adv));
  pbl_test_assert_eq(s_report_data[2], 6);
  pbl_test_assert_eq(s_got_num_chrs, 2);
  pbl_test_assert_eq(s_chrs[0].cccd_handle, 0x13);
  pbl_test_assert_eq(s_result, BLECentralResultAttErrorBase + 3);
  pbl_test_assert_eq(s_conn, 42);
}

PBL_TEST(ble_central, reads_carry_their_value) {
  static const uint8_t value[] = {1, 2, 3};

  prv_queue((BLECentralEventRecord){.type = BLECentralEventRead, .conn = 42, .handle = 0x40}, value,
            sizeof(value));
  prv_deliver(PebbleTask_App);
  pbl_test_assert_eq(s_num_calls, 1);
  pbl_test_assert_eq(s_got_handle, 0x40);
  pbl_test_assert_eq(s_got_len, 3);
  pbl_test_assert_eq(s_got_data[2], 3);
}

PBL_TEST(ble_central, other_processes_events_are_not_taken) {
  prv_queue((BLECentralEventRecord){.type = BLECentralEventConnected, .conn = 42}, nullptr, 0);
  prv_deliver(PebbleTask_Worker);
  pbl_test_assert_eq(s_num_calls, 0);
  prv_deliver(PebbleTask_App);
  pbl_test_assert_eq(s_num_calls, 1);
}

PBL_TEST(ble_central, releasing_in_a_handler_stops_the_drain) {
  prv_queue((BLECentralEventRecord){.type = BLECentralEventConnected, .conn = 42}, nullptr, 0);
  prv_queue((BLECentralEventRecord){.type = BLECentralEventDisconnected, .conn = 42}, nullptr, 0);
  s_release_in_handler = true;
  prv_deliver(PebbleTask_App);
  pbl_test_assert_eq(s_num_calls, 1);
  pbl_test_assert(s_app_state.session == nullptr);
}

PBL_TEST(ble_central, dropped_events_are_counted) {
  s_dropped = 5;
  prv_queue((BLECentralEventRecord){.type = BLECentralEventConnected, .conn = 42}, nullptr, 0);
  prv_deliver(PebbleTask_App);
  pbl_test_assert_eq(s_app_state.session->dropped, 5);
}

PBL_TEST(ble_central, missing_handlers_are_skipped) {
  pbl_test_assert_eq(ble_central_set_handlers((BLECentralHandlers){.read = prv_read}, nullptr),
                     BLECentralResultOk);
  prv_queue((BLECentralEventRecord){.type = BLECentralEventConnected, .conn = 42}, nullptr, 0);
  prv_queue((BLECentralEventRecord){.type = BLECentralEventRead, .conn = 42}, nullptr, 0);
  prv_deliver(PebbleTask_App);
  pbl_test_assert_eq(s_num_calls, 1);
  pbl_test_assert_eq(strcmp(s_calls[0], "read"), 0);
}

// Requests
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central, scan_filters_are_copied) {
  const Uuid uuids[2] = {BLE_SIG_UUID(0x180D), BLE_SIG_UUID(0x1816)};

  pbl_test_assert_eq(ble_central_scan_start(&(BLEScanFilter){
                       .service_uuids = uuids,
                       .num_service_uuids = 2,
                       .name_prefix = "Tesla",
                       .active = true,
                       .filter_duplicates = true,
                       .duration_ms = 10000,
                     }),
                     BLECentralResultOk);
  pbl_test_assert_eq(s_req.num_uuids, 2);
  pbl_test_assert(uuid_equal(&s_req.uuids[1], &uuids[1]));
  pbl_test_assert_eq(strcmp(s_req.name_prefix, "Tesla"), 0);
  pbl_test_assert(s_req.active);
  pbl_test_assert(s_req.filter_duplicates);
  pbl_test_assert_eq(s_req.duration_ms, 10000);
}

PBL_TEST(ble_central, bad_scan_filters_are_refused) {
  pbl_test_assert_eq(ble_central_scan_start(nullptr), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_scan_start(&(BLEScanFilter){.num_service_uuids = 1}),
                     BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_scan_start(&(
                         BLEScanFilter){.name_prefix = "a name that is far too long for a filter"}),
                     BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(
      ble_central_scan_start(&(BLEScanFilter){.name_prefix = "12345678901234567890"}),
      BLECentralResultOk);
}

PBL_TEST(ble_central, connect_gives_the_connection) {
  const BLEAddress addr = {};
  BLEConnection conn = 0;

  pbl_test_assert_eq(ble_central_connect(&addr, 0, BLECentralPriorityHigh, &conn),
                     BLECentralResultOk);
  pbl_test_assert_eq(conn, 42);
  s_rc = BLECentralResultErrorBusy;
  pbl_test_assert_eq(ble_central_connect(&addr, 0, BLECentralPriorityHigh, &conn),
                     BLECentralResultErrorBusy);
  pbl_test_assert_eq(conn, 0);
  pbl_test_assert_eq(ble_central_connect(nullptr, 0, BLECentralPriorityHigh, &conn),
                     BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central, discover_checks_its_arguments) {
  const Uuid svc = BLE_SIG_UUID(0x180D);
  const Uuid chrs[9] = {};

  pbl_test_assert_eq(ble_central_discover(42, &svc, chrs, 8), BLECentralResultOk);
  pbl_test_assert_eq(s_num_chrs, 8);
  pbl_test_assert_eq(ble_central_discover(42, &svc, chrs, 9), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_discover(42, &svc, chrs, 0), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_discover(42, nullptr, chrs, 1), BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central, writes_check_their_arguments) {
  static const uint8_t big[BLE_WRITE_MAX_LENGTH + 1];

  pbl_test_assert_eq(ble_central_write(42, 0x30, big, 20), BLECentralResultOk);
  pbl_test_assert(s_with_rsp);
  pbl_test_assert_eq(s_len, 20);
  pbl_test_assert_eq(ble_central_write_without_response(42, 0x30, big, 20), BLECentralResultOk);
  pbl_test_assert(!s_with_rsp);
  pbl_test_assert_eq(ble_central_write(42, 0x30, big, sizeof(big)),
                     BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_write(42, 0, big, 1), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_write(42, 0x30, big, 0), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_write(42, 0x30, nullptr, 1), BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central, subscribing_picks_notify_or_indicate) {
  const BLECharacteristic notify = {
    .value_handle = 0x12,
    .cccd_handle = 0x13,
    .properties = BLE_CHARACTERISTIC_PROPERTY_NOTIFY | BLE_CHARACTERISTIC_PROPERTY_INDICATE,
  };
  const BLECharacteristic indicate = {
    .value_handle = 0x15,
    .cccd_handle = 0x16,
    .properties = BLE_CHARACTERISTIC_PROPERTY_INDICATE,
  };
  const BLECharacteristic neither = {.value_handle = 0x18, .cccd_handle = 0x19};
  const BLECharacteristic no_cccd = {.value_handle = 0x18, .properties = 0x10};

  pbl_test_assert_eq(ble_central_subscribe(42, &notify, true), BLECentralResultOk);
  pbl_test_assert_eq(s_handle, 0x13);
  pbl_test_assert_eq(s_value, 1);
  pbl_test_assert_eq(ble_central_subscribe(42, &indicate, true), BLECentralResultOk);
  pbl_test_assert_eq(s_value, 2);
  pbl_test_assert_eq(ble_central_subscribe(42, &indicate, false), BLECentralResultOk);
  pbl_test_assert_eq(s_value, 0);
  pbl_test_assert_eq(ble_central_subscribe(42, &neither, true), BLECentralResultErrorInvalidArgs);
  pbl_test_assert_eq(ble_central_subscribe(42, &no_cccd, true), BLECentralResultErrorInvalidArgs);
}

PBL_TEST(ble_central, the_mtu_is_asked_for) {
  pbl_test_assert_eq(ble_central_get_mtu(42), 185);
}

// Advertising data
////////////////////////////////////////////////////////////////

PBL_TEST(ble_central, ad_structures_are_found) {
  static const uint8_t adv[] = {
    0x02,
    BLE_AD_TYPE_FLAGS,
    0x06,
    0x03,
    BLE_AD_TYPE_SERVICE_UUIDS16,
    0x0D,
    0x18,
    0x06,
    BLE_AD_TYPE_NAME,
    'P',
    'o',
    'l',
    'a',
    'r',
    0x01,
    BLE_AD_TYPE_TX_POWER,
  };
  uint8_t len;
  const uint8_t *name = ble_ad_find(adv, sizeof(adv), BLE_AD_TYPE_NAME, &len);

  pbl_test_assert(name != nullptr);
  pbl_test_assert_eq(len, 5);
  pbl_test_assert_eq(memcmp(name, "Polar", 5), 0);

  const uint8_t *uuids = ble_ad_find(adv, sizeof(adv), BLE_AD_TYPE_SERVICE_UUIDS16, &len);
  pbl_test_assert_eq(len, 2);
  pbl_test_assert_eq(uuids[0] | (uuids[1] << 8), 0x180D);

  /* Present, but empty. */
  pbl_test_assert(ble_ad_find(adv, sizeof(adv), BLE_AD_TYPE_TX_POWER, &len) != nullptr);
  pbl_test_assert_eq(len, 0);

  pbl_test_assert(ble_ad_find(adv, sizeof(adv), BLE_AD_TYPE_MANUFACTURER_DATA, &len) == nullptr);
  pbl_test_assert_eq(len, 0);
  pbl_test_assert(ble_ad_find(nullptr, 0, BLE_AD_TYPE_FLAGS, nullptr) == nullptr);
}

PBL_TEST(ble_central, truncated_ad_data_is_not_overread) {
  static const uint8_t truncated[] = {0x02, BLE_AD_TYPE_FLAGS, 0x06, 0x09, BLE_AD_TYPE_NAME, 'a'};
  static const uint8_t zero[] = {0x00, BLE_AD_TYPE_NAME, 'a'};
  uint8_t len;

  pbl_test_assert(ble_ad_find(truncated, sizeof(truncated), BLE_AD_TYPE_NAME, &len) == nullptr);
  pbl_test_assert(ble_ad_find(truncated, sizeof(truncated), BLE_AD_TYPE_FLAGS, &len) != nullptr);
  pbl_test_assert(ble_ad_find(zero, sizeof(zero), BLE_AD_TYPE_NAME, &len) == nullptr);
  pbl_test_assert(ble_ad_find(truncated, 1, BLE_AD_TYPE_FLAGS, &len) == nullptr);
}
