/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/central.h>
#include <pbl/kernel/types.h>

#include <host/ble_hs.h>
#include <host/ble_sm.h>
#include <os/os_mbuf.h>
#include <pbl_test.h>

#define HANDLE    7
#define HANDLE_2  8
#define MTU       247
#define SVC_START 0x10
#define SVC_END   0x20

static const ble_addr_t s_strap = {BLE_ADDR_RANDOM, {1, 2, 3, 4, 5, 0xc6}};
static const ble_addr_t s_car = {BLE_ADDR_PUBLIC, {6, 5, 4, 3, 2, 1}};

/* The clock */

static uint64_t s_now;

uint64_t pbl_uptime_ticks(void) {
  return s_now;
}

/* The host task: the event that runs the subsystem, when it waits to */

static struct ble_npl_event *s_queued;
static int s_num_retries_armed;

struct ble_npl_eventq *nimble_port_get_dflt_eventq(void) {
  return nullptr;
}

void npl_pbl_eventq_put(struct ble_npl_eventq *evq, struct ble_npl_event *ev) {
  s_queued = ev;
}

static struct ble_npl_event s_retry_ev;

void npl_pbl_callout_init(struct ble_npl_callout *co, struct ble_npl_eventq *evq,
                          ble_npl_event_fn *ev_cb, void *ev_arg) {
  ble_npl_event_init(&s_retry_ev, ev_cb, ev_arg);
}

ble_npl_error_t npl_pbl_callout_reset(struct ble_npl_callout *co, ble_npl_time_t ticks) {
  s_num_retries_armed++;
  return BLE_NPL_OK;
}

static void prv_run(void) {
  while (s_queued != nullptr) {
    struct ble_npl_event *ev = s_queued;

    s_queued = nullptr;
    ev->fn(ev);
  }
}

/* The host */

static bool s_enabled;

int ble_hs_is_enabled(void) {
  return s_enabled;
}

int ble_hs_id_infer_auto(int privacy, uint8_t *out_addr_type) {
  *out_addr_type = BLE_OWN_ADDR_RANDOM;
  return 0;
}

/* Scanning */

static bool s_scanning;
static int s_num_scans;
static int s_num_scan_cancels;
static int32_t s_scan_duration;
static struct ble_gap_disc_params s_scan_params;
static ble_gap_event_fn *s_scan_cb;

int ble_gap_disc(uint8_t own_addr_type, int32_t duration_ms,
                 const struct ble_gap_disc_params *disc_params, ble_gap_event_fn *cb,
                 void *cb_arg) {
  pbl_test_assert(!s_scanning);
  s_scanning = true;
  s_num_scans++;
  s_scan_duration = duration_ms;
  s_scan_params = *disc_params;
  s_scan_cb = cb;
  return 0;
}

int ble_gap_disc_cancel(void) {
  if (!s_scanning) {
    return BLE_HS_EALREADY;
  }
  s_scanning = false;
  s_num_scan_cancels++;
  return 0;
}

/* Connections */

static bool s_connecting;
static int s_num_connects;
static int s_connect_rc;
static ble_addr_t s_connect_addr;
static int32_t s_connect_timeout;
static struct ble_gap_conn_params s_connect_params;
static ble_gap_event_fn *s_conn_cb;
static void *s_conn_arg;
static int s_num_conn_cancels;
static int s_num_terminates;
static uint16_t s_terminated;
static int s_num_updates;
static struct ble_gap_upd_params s_update_params;

int ble_gap_connect(uint8_t own_addr_type, const ble_addr_t *peer_addr, int32_t duration_ms,
                    const struct ble_gap_conn_params *params, ble_gap_event_fn *cb, void *cb_arg) {
  if (s_connect_rc != 0) {
    return s_connect_rc;
  }
  /* The stack makes one connection at a time, and does not scan meanwhile. */
  pbl_test_assert(!s_connecting);
  pbl_test_assert(!s_scanning);
  s_connecting = true;
  s_num_connects++;
  s_connect_addr = *peer_addr;
  s_connect_timeout = duration_ms;
  s_connect_params = *params;
  s_conn_cb = cb;
  s_conn_arg = cb_arg;
  return 0;
}

int ble_gap_conn_cancel(void) {
  s_num_conn_cancels++;
  return 0;
}

int ble_gap_terminate(uint16_t conn_handle, uint8_t hci_reason) {
  s_num_terminates++;
  s_terminated = conn_handle;
  return 0;
}

int ble_gap_update_params(uint16_t conn_handle, const struct ble_gap_upd_params *params) {
  s_num_updates++;
  s_update_params = *params;
  return 0;
}

uint16_t ble_att_mtu(uint16_t conn_handle) {
  return MTU;
}

static struct ble_sm_io s_injected;
static int s_num_injected;

int ble_sm_inject_io(uint16_t conn_handle, struct ble_sm_io *pkey) {
  s_injected = *pkey;
  s_num_injected++;
  return 0;
}

/* GATT: one procedure runs at a time on a connection */

enum proc {
  PROC_NONE,
  PROC_MTU,
  PROC_SVC,
  PROC_CHRS,
  PROC_DSCS,
  PROC_READ,
  PROC_WRITE,
};

static enum proc s_proc;
static uint16_t s_proc_conn;
static uint16_t s_proc_handle;
static uint16_t s_proc_end;
static uint8_t s_proc_data[PBL_BT_CENTRAL_MAX_WRITE_LEN];
static uint16_t s_proc_len;
static void *s_proc_cb;
static void *s_proc_arg;
static int s_num_no_rsp;
static int s_no_rsp_rc;
static uint8_t s_no_rsp_data[8];

static void prv_start_proc(enum proc proc, uint16_t conn, uint16_t handle, void *cb, void *arg) {
  pbl_test_assert_eq(s_proc, PROC_NONE);
  s_proc = proc;
  s_proc_conn = conn;
  s_proc_handle = handle;
  s_proc_cb = cb;
  s_proc_arg = arg;
}

int ble_gattc_exchange_mtu(uint16_t conn_handle, ble_gatt_mtu_fn *cb, void *cb_arg) {
  prv_start_proc(PROC_MTU, conn_handle, 0, cb, cb_arg);
  return 0;
}

int ble_gattc_disc_svc_by_uuid(uint16_t conn_handle, const ble_uuid_t *uuid,
                               ble_gatt_disc_svc_fn *cb, void *cb_arg) {
  prv_start_proc(PROC_SVC, conn_handle, 0, cb, cb_arg);
  return 0;
}

int ble_gattc_disc_all_chrs(uint16_t conn_handle, uint16_t start_handle, uint16_t end_handle,
                            ble_gatt_chr_fn *cb, void *cb_arg) {
  pbl_test_assert_eq(start_handle, SVC_START);
  pbl_test_assert_eq(end_handle, SVC_END);
  prv_start_proc(PROC_CHRS, conn_handle, start_handle, cb, cb_arg);
  return 0;
}

int ble_gattc_disc_all_dscs(uint16_t conn_handle, uint16_t start_handle, uint16_t end_handle,
                            ble_gatt_dsc_fn *cb, void *cb_arg) {
  prv_start_proc(PROC_DSCS, conn_handle, start_handle, cb, cb_arg);
  s_proc_end = end_handle;
  return 0;
}

int ble_gattc_read(uint16_t conn_handle, uint16_t attr_handle, ble_gatt_attr_fn *cb, void *cb_arg) {
  prv_start_proc(PROC_READ, conn_handle, attr_handle, cb, cb_arg);
  return 0;
}

int ble_gattc_write_flat(uint16_t conn_handle, uint16_t attr_handle, const void *data,
                         uint16_t data_len, ble_gatt_attr_fn *cb, void *cb_arg) {
  prv_start_proc(PROC_WRITE, conn_handle, attr_handle, cb, cb_arg);
  memcpy(s_proc_data, data, data_len);
  s_proc_len = data_len;
  return 0;
}

int ble_gattc_write_no_rsp_flat(uint16_t conn_handle, uint16_t attr_handle, const void *data,
                                uint16_t data_len) {
  if (s_no_rsp_rc != 0) {
    return s_no_rsp_rc;
  }
  /* Behind what runs. */
  pbl_test_assert_eq(s_proc, PROC_NONE);
  memcpy(s_no_rsp_data, data, (data_len < sizeof(s_no_rsp_data)) ? data_len : 0);
  s_num_no_rsp++;
  return 0;
}

/* UUIDs and buffers, as far as the tests use them: 16-bit UUIDs only */

int ble_uuid_cmp(const ble_uuid_t *uuid1, const ble_uuid_t *uuid2) {
  if (uuid1->type != uuid2->type) {
    return 1;
  }
  return BLE_UUID16(uuid1)->value != BLE_UUID16(uuid2)->value;
}

int ble_uuid_init_from_buf(ble_uuid_any_t *uuid, const void *buf, size_t len) {
  const uint8_t *b = buf;

  if (len != 2U) {
    return BLE_HS_EINVAL;
  }
  uuid->u16.u.type = BLE_UUID_TYPE_16;
  uuid->u16.value = (uint16_t)(b[0] | (b[1] << 8));
  return 0;
}

/* An mbuf the tests hand over: the data follow the header */
struct test_mbuf {
  struct os_mbuf om;
  struct os_mbuf_pkthdr hdr;
  uint8_t data[64];
};

static struct test_mbuf s_mbuf;

static struct os_mbuf *prv_mbuf(const void *data, uint16_t len) {
  memset(&s_mbuf, 0, sizeof(s_mbuf));
  s_mbuf.om.om_flags = 0;
  s_mbuf.om.om_pkthdr_len = sizeof(struct os_mbuf_pkthdr);
  s_mbuf.hdr.omp_len = len;
  memcpy(s_mbuf.data, data, len);
  return &s_mbuf.om;
}

int os_mbuf_copydata(const struct os_mbuf *om, int off, int len, void *dst) {
  memcpy(dst, &s_mbuf.data[off], (size_t)len);
  return 0;
}

/* The client */

#define MAX_EVENTS 32

struct recorded {
  struct pbl_bt_central_event ev;
  uint8_t data[64];
  struct pbl_bt_central_chr chrs[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS];
};

static struct recorded s_events[MAX_EVENTS];
static int s_num_events;

static void prv_event_fn(struct pbl_bt_central_client *client,
                         const struct pbl_bt_central_event *ev) {
  struct recorded *r;

  pbl_test_assert(s_num_events < MAX_EVENTS);
  r = &s_events[s_num_events++];
  r->ev = *ev;
  if (ev->type == PBL_BT_CENTRAL_EVENT_SCAN_REPORT) {
    memcpy(r->data, ev->scan.data, ev->scan.len);
  } else if (ev->type == PBL_BT_CENTRAL_EVENT_DISCOVERED) {
    memcpy(r->chrs, ev->disc.chrs, ev->disc.num_chrs * sizeof(ev->disc.chrs[0]));
  } else if (ev->type == PBL_BT_CENTRAL_EVENT_NOTIFIED || ev->type == PBL_BT_CENTRAL_EVENT_READ) {
    if (ev->value.data != nullptr) {
      memcpy(r->data, ev->value.data, ev->value.len);
    }
  }
}

static struct pbl_bt_central_client s_client = {.fn = prv_event_fn};
static struct pbl_bt_central_client s_other = {.fn = prv_event_fn};

static const struct recorded *prv_last(void) {
  pbl_test_assert(s_num_events > 0);
  return &s_events[s_num_events - 1];
}

static void prv_expect(int n) {
  pbl_test_assert_eq(s_num_events, n);
}

/* What the stack tells */

static void prv_adv(const ble_addr_t *addr, uint8_t type, const uint8_t *data, uint8_t len) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_DISC,
    .disc = {.event_type = type, .length_data = len, .addr = *addr, .rssi = -60, .data = data},
  };

  pbl_test_assert(s_scan_cb != nullptr);
  pbl_test_assert_eq(s_scan_cb(&event, nullptr), 0);
}

static void prv_conn_event(struct ble_gap_event *event) {
  pbl_test_assert(s_conn_cb != nullptr);
  s_conn_cb(event, s_conn_arg);
  prv_run();
}

static void prv_connected(uint16_t handle, int status) {
  pbl_test_assert(s_connecting);
  s_connecting = false;
  prv_conn_event(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_CONNECT,
    .connect = {.conn_handle = handle, .status = status},
  });
}

static void prv_disconnected(uint16_t handle, int reason) {
  prv_conn_event(&(struct ble_gap_event){
    .type = BLE_GAP_EVENT_DISCONNECT,
    .disconnect = {.reason = reason, .conn = {.conn_handle = handle}},
  });
}

static void prv_answer_mtu(void) {
  pbl_test_assert_eq(s_proc, PROC_MTU);
  s_proc = PROC_NONE;
  ((ble_gatt_mtu_fn *)s_proc_cb)(s_proc_conn, &(struct ble_gatt_error){.status = 0}, MTU,
                                 s_proc_arg);
  prv_run();
}

static void prv_answer_attr(int status, const void *data, uint16_t len) {
  struct ble_gatt_attr attr = {.handle = s_proc_handle};

  pbl_test_assert(s_proc == PROC_READ || s_proc == PROC_WRITE);
  if (data != nullptr) {
    attr.om = prv_mbuf(data, len);
  }
  s_proc = PROC_NONE;
  ((ble_gatt_attr_fn *)s_proc_cb)(s_proc_conn, &(struct ble_gatt_error){.status = status}, &attr,
                                  s_proc_arg);
  prv_run();
}

/* Scans and connects the client to the strap, with its MTU exchanged */
static uint32_t prv_connect(uint16_t handle) {
  uint32_t conn = 0;

  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  prv_run();
  prv_connected(handle, 0);
  prv_answer_mtu();
  return conn;
}

PBL_TEST_SETUP(bt_central) {
  s_now = 0;
  s_queued = nullptr;
  s_num_retries_armed = 0;
  s_enabled = true;
  s_scanning = false;
  s_num_scans = 0;
  s_num_scan_cancels = 0;
  s_scan_cb = nullptr;
  s_connecting = false;
  s_num_connects = 0;
  s_connect_rc = 0;
  s_conn_cb = nullptr;
  s_num_conn_cancels = 0;
  s_num_terminates = 0;
  s_num_updates = 0;
  s_num_injected = 0;
  s_proc = PROC_NONE;
  s_num_no_rsp = 0;
  s_no_rsp_rc = 0;
  s_num_events = 0;
  s_client.active = false;
  s_other.active = false;

  pbl_bt__central_init();
  pbl_test_assert_eq(pbl_bt_central_client_add(&s_client), 0);
}

PBL_TEST_TEARDOWN(bt_central) {
  pbl_bt_central_client_release(&s_client);
  pbl_bt_central_client_release(&s_other);
  prv_run();
}

/* Clients */

PBL_TEST(bt_central, client_is_added_once) {
  pbl_test_assert_eq(pbl_bt_central_client_add(&s_client), -EALREADY);
  pbl_test_assert_eq(pbl_bt_central_client_add(nullptr), -EINVAL);
}

/* Scanning */

PBL_TEST(bt_central, scan_reports_what_passes_the_filters) {
  struct pbl_bt_central_scan_params params = {.num_uuids = 1, .filter_duplicates = true};
  /* Flags, then the Heart Rate service */
  static const uint8_t s_hr[] = {
    2, BLE_HS_ADV_TYPE_FLAGS, 6, 3, BLE_HS_ADV_TYPE_COMP_UUIDS16, 0x0d, 0x18
  };
  static const uint8_t s_other_svc[] = {3, BLE_HS_ADV_TYPE_COMP_UUIDS16, 0x0f, 0x18};
  static const uint8_t s_rsp[] = {4, BLE_HS_ADV_TYPE_COMP_NAME, 'H', 'R', 'M'};

  params.uuids[0].u16 = (ble_uuid16_t)BLE_UUID16_INIT(0x180d);
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  pbl_test_assert(!s_scanning);
  prv_run();
  pbl_test_assert(s_scanning);
  pbl_test_assert(s_scan_params.passive);
  pbl_test_assert(s_scan_params.filter_duplicates);
  pbl_test_assert_eq(s_scan_duration, CONFIG_BT_CENTRAL_SCAN_MAX_DURATION_S * 1000);

  prv_adv(&s_strap, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_hr, sizeof(s_hr));
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_SCAN_REPORT);
  pbl_test_assert_eq(ble_addr_cmp(&prv_last()->ev.scan.addr, &s_strap), 0);
  pbl_test_assert(prv_last()->ev.scan.connectable);
  pbl_test_assert(!prv_last()->ev.scan.scan_rsp);
  pbl_test_assert_eq(prv_last()->ev.scan.rssi, -60);
  pbl_test_assert_mem_eq(prv_last()->data, s_hr, sizeof(s_hr));

  /* Another service, and the scan response of an accessory that did not pass */
  prv_adv(&s_car, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_other_svc, sizeof(s_other_svc));
  prv_adv(&s_car, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, s_rsp, sizeof(s_rsp));
  prv_expect(1);

  /* The scan response of one that passed */
  prv_adv(&s_strap, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, s_rsp, sizeof(s_rsp));
  prv_expect(2);
  pbl_test_assert(prv_last()->ev.scan.scan_rsp);
  pbl_test_assert(!prv_last()->ev.scan.connectable);
}

PBL_TEST(bt_central, scan_filters_on_the_name) {
  struct pbl_bt_central_scan_params params = {.active = true};
  static const uint8_t s_vehicle[] = {4, BLE_HS_ADV_TYPE_COMP_NAME, 'S', '1', 'C'};
  static const uint8_t s_short[] = {2, BLE_HS_ADV_TYPE_INCOMP_NAME, 'S'};
  static const uint8_t s_malformed[] = {9, BLE_HS_ADV_TYPE_COMP_NAME, 'S', '1'};

  strcpy(params.name_prefix, "S1");
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  pbl_test_assert(!s_scan_params.passive);

  prv_adv(&s_car, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_short, sizeof(s_short));
  prv_adv(&s_car, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_malformed, sizeof(s_malformed));
  prv_expect(0);
  prv_adv(&s_car, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_vehicle, sizeof(s_vehicle));
  prv_expect(1);
}

PBL_TEST(bt_central, scan_matches_a_16_bit_uuid_written_in_128_bits) {
  struct pbl_bt_central_scan_params params = {.num_uuids = 1};
  ble_uuid128_t hr = BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10,
                                      0x00, 0x00, 0x0d, 0x18, 0x00, 0x00);
  static const uint8_t s_hr[] = {3, BLE_HS_ADV_TYPE_COMP_UUIDS16, 0x0d, 0x18};

  params.uuids[0].u128 = hr;
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  prv_adv(&s_strap, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_hr, sizeof(s_hr));
  prv_expect(1);
}

PBL_TEST(bt_central, one_client_scans_at_a_time) {
  struct pbl_bt_central_scan_params params = {0};

  pbl_test_assert_eq(pbl_bt_central_client_add(&s_other), 0);
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_other, &params), -EBUSY);
  pbl_test_assert_eq(pbl_bt_central_scan_stop(&s_other), -EALREADY);

  /* The client's own scan is replaced */
  prv_run();
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  pbl_test_assert_eq(s_num_scan_cancels, 1);
  pbl_test_assert_eq(s_num_scans, 2);
  pbl_test_assert(s_scanning);
}

PBL_TEST(bt_central, scan_stop_is_told) {
  struct pbl_bt_central_scan_params params = {0};
  static const uint8_t s_any[] = {2, BLE_HS_ADV_TYPE_FLAGS, 6};

  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  pbl_test_assert_eq(pbl_bt_central_scan_stop(&s_client), 0);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_SCAN_STOPPED);
  pbl_test_assert_eq(prv_last()->ev.status, 0);

  /* What the stack still reports is not */
  prv_adv(&s_strap, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, s_any, sizeof(s_any));
  prv_run();
  pbl_test_assert(!s_scanning);
  prv_expect(1);
  pbl_test_assert_eq(pbl_bt_central_scan_stop(&s_client), -EALREADY);
}

PBL_TEST(bt_central, scan_runs_out) {
  struct pbl_bt_central_scan_params params = {.duration_ms = 5000};

  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  pbl_test_assert_eq(s_scan_duration, 5000);

  s_scanning = false;
  s_scan_cb(&(struct ble_gap_event){.type = BLE_GAP_EVENT_DISC_COMPLETE}, nullptr);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_SCAN_STOPPED);
  pbl_test_assert_eq(prv_last()->ev.status, -ETIMEDOUT);

  /* The host stopped */
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  s_scanning = false;
  s_enabled = false;
  s_scan_cb(&(struct ble_gap_event){.type = BLE_GAP_EVENT_DISC_COMPLETE}, nullptr);
  pbl_test_assert_eq(prv_last()->ev.status, -ENOTCONN);
}

PBL_TEST(bt_central, scan_needs_bluetooth_and_valid_params) {
  struct pbl_bt_central_scan_params params = {.num_uuids = PBL_BT_CENTRAL_MAX_SCAN_UUIDS + 1};

  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), -EINVAL);
  params.num_uuids = 0;
  memset(params.name_prefix, 'x', sizeof(params.name_prefix));
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), -EINVAL);
  params.name_prefix[0] = '\0';
  s_enabled = false;
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), -ENOTCONN);
}

PBL_TEST(bt_central, scan_pauses_while_connecting) {
  struct pbl_bt_central_scan_params params = {.duration_ms = 10000};
  uint32_t conn;

  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  pbl_test_assert(s_scanning);

  s_now = 4 * PBL_TICK_HZ;
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  prv_run();
  pbl_test_assert(!s_scanning);
  pbl_test_assert(s_connecting);

  /* It goes on afterwards, for what is left of its time */
  prv_connected(HANDLE, 0);
  pbl_test_assert(s_scanning);
  pbl_test_assert_eq(s_num_scans, 2);
  pbl_test_assert_eq(s_scan_duration, 6000);
}

/* Connections */

PBL_TEST(bt_central, connect) {
  uint32_t conn;

  pbl_test_assert_eq(pbl_bt_central_connect(&s_client, &s_strap, 3000,
                                            PBL_BT_CENTRAL_CONN_PRIORITY_LOW_POWER, &conn),
                     0);
  pbl_test_assert(conn != 0U);
  prv_run();
  pbl_test_assert_eq(s_num_connects, 1);
  pbl_test_assert_eq(ble_addr_cmp(&s_connect_addr, &s_strap), 0);
  pbl_test_assert_eq(s_connect_timeout, 3000);
  /* Made fast, to be sure it is made */
  pbl_test_assert_eq(s_connect_params.itvl_max, BLE_GAP_CONN_ITVL_MS(50));
  pbl_test_assert_eq(s_connect_params.latency, 0);

  prv_connected(HANDLE, 0);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_CONNECTED);
  pbl_test_assert_eq(prv_last()->ev.conn, conn);
  pbl_test_assert_eq(prv_last()->ev.status, 0);

  /* The MTU is exchanged first, and told */
  pbl_test_assert_eq(s_proc, PROC_MTU);
  s_conn_cb(
      &(struct ble_gap_event){
        .type = BLE_GAP_EVENT_MTU,
        .mtu = {.conn_handle = HANDLE, .value = MTU}
      },
      s_conn_arg);
  pbl_test_assert_eq(s_num_updates, 0);
  prv_answer_mtu();
  /* Then at the priority asked for */
  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert_eq(s_update_params.itvl_min, BLE_GAP_CONN_ITVL_MS(300));
  pbl_test_assert_eq(s_update_params.latency, 2);
  prv_expect(2);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_MTU);
  pbl_test_assert_eq(prv_last()->ev.mtu, MTU);
  pbl_test_assert_eq(pbl_bt_central_get_mtu(&s_client, conn), MTU);

  /* Not twice */
  uint32_t again;
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &again),
      -EALREADY);
}

PBL_TEST(bt_central, a_fast_connection_stays_as_made) {
  uint32_t conn;

  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_HIGH, &conn), 0);
  prv_run();
  prv_connected(HANDLE, 0);
  prv_answer_mtu();
  pbl_test_assert_eq(s_num_updates, 0);
}

PBL_TEST(bt_central, connect_timeout_is_capped) {
  uint32_t conn;

  pbl_test_assert_eq(pbl_bt_central_connect(&s_client, &s_strap, 3600000,
                                            PBL_BT_CENTRAL_CONN_PRIORITY_HIGH, &conn),
                     0);
  prv_run();
  pbl_test_assert_eq(s_connect_timeout, CONFIG_BT_CENTRAL_CONNECT_MAX_TIMEOUT_MS);
}

PBL_TEST(bt_central, failed_connection_is_told_and_freed) {
  uint32_t conn;

  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  prv_run();
  prv_connected(BLE_HS_CONN_HANDLE_NONE, BLE_HS_ETIMEOUT);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.status, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_bt_central_disconnect(&s_client, conn), -ENOENT);

  /* A refused start is told too */
  s_connect_rc = BLE_HS_EINVAL;
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  prv_run();
  prv_expect(2);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_CONNECTED);
  pbl_test_assert_eq(prv_last()->ev.status, -EIO);
}

PBL_TEST(bt_central, connections_are_made_one_at_a_time) {
  uint32_t first;
  uint32_t second;

  if (CONFIG_BT_CENTRAL_MAX_CONNECTIONS < 2) {
    return;
  }

  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &first),
      0);
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_car, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &second),
      0);
  pbl_test_assert(first != second);
  prv_run();
  pbl_test_assert_eq(s_num_connects, 1);
  pbl_test_assert_eq(ble_addr_cmp(&s_connect_addr, &s_strap), 0);

  prv_connected(HANDLE, 0);
  pbl_test_assert_eq(s_num_connects, 2);
  pbl_test_assert_eq(ble_addr_cmp(&s_connect_addr, &s_car), 0);
}

PBL_TEST(bt_central, connections_are_limited) {
  uint32_t conn;
  ble_addr_t addr = s_strap;

  for (int i = 0; i < CONFIG_BT_CENTRAL_MAX_CONNECTIONS; i++) {
    addr.val[0] = (uint8_t)i;
    pbl_test_assert_eq(
        pbl_bt_central_connect(&s_client, &addr, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
        0);
  }
  addr.val[0] = 0xff;
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &addr, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      -ENOMEM);
}

PBL_TEST(bt_central, connect_needs_bluetooth_and_valid_params) {
  uint32_t conn;

  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, nullptr, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      -EINVAL);
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, (enum pbl_bt_central_conn_priority)7, &conn),
      -EINVAL);
  s_enabled = false;
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      -ENOTCONN);
}

PBL_TEST(bt_central, disconnect) {
  const uint32_t conn = prv_connect(HANDLE);

  s_num_events = 0;
  pbl_test_assert_eq(pbl_bt_central_disconnect(&s_client, conn), 0);
  prv_run();
  pbl_test_assert_eq(s_num_terminates, 1);
  pbl_test_assert_eq(s_terminated, HANDLE);
  pbl_test_assert_eq(pbl_bt_central_disconnect(&s_client, conn), -ENOENT);

  prv_disconnected(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_LOCAL));
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_DISCONNECTED);
  pbl_test_assert_eq(prv_last()->ev.conn, conn);
  pbl_test_assert_eq(pbl_bt_central_get_mtu(&s_client, conn), 0);
}

PBL_TEST(bt_central, disconnect_while_queued_or_connecting) {
  uint32_t conn;

  /* Waiting for its turn: told at once */
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  pbl_test_assert_eq(pbl_bt_central_disconnect(&s_client, conn), 0);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.status, -ECANCELED);
  prv_run();
  pbl_test_assert_eq(s_num_connects, 0);

  /* Being made: cancelled */
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  prv_run();
  pbl_test_assert_eq(pbl_bt_central_disconnect(&s_client, conn), 0);
  prv_run();
  pbl_test_assert_eq(s_num_conn_cancels, 1);
  prv_connected(BLE_HS_CONN_HANDLE_NONE, BLE_HS_EAPP);
  prv_expect(2);
  pbl_test_assert_eq(prv_last()->ev.status, -ECANCELED);

  /* Made all the same: dropped */
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  prv_run();
  pbl_test_assert_eq(pbl_bt_central_disconnect(&s_client, conn), 0);
  prv_connected(HANDLE, 0);
  pbl_test_assert_eq(s_num_terminates, 1);
  prv_expect(3);
  pbl_test_assert_eq(prv_last()->ev.status, -ECANCELED);
  prv_disconnected(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_LOCAL));
  prv_expect(3);
}

PBL_TEST(bt_central, priority_changes) {
  const uint32_t conn = prv_connect(HANDLE);

  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert_eq(
      pbl_bt_central_set_priority(&s_client, conn, PBL_BT_CENTRAL_CONN_PRIORITY_HIGH), 0);
  pbl_test_assert_eq(s_num_updates, 2);
  pbl_test_assert_eq(s_update_params.itvl_max, BLE_GAP_CONN_ITVL_MS(50));
  pbl_test_assert_eq(
      pbl_bt_central_set_priority(&s_client, conn + 1, PBL_BT_CENTRAL_CONN_PRIORITY_HIGH), -ENOENT);
}

PBL_TEST(bt_central, pairing_is_refused) {
  prv_connect(HANDLE);

  s_conn_cb(
      &(struct ble_gap_event){
        .type = BLE_GAP_EVENT_PASSKEY_ACTION,
        .passkey =
            {.conn_handle = HANDLE, .params = {.action = BLE_SM_IOACT_NUMCMP, .numcmp = 123456}},
      },
      s_conn_arg);
  pbl_test_assert_eq(s_num_injected, 1);
  pbl_test_assert_eq(s_injected.numcmp_accept, 0);

  pbl_test_assert_eq(
      s_conn_cb(&(struct ble_gap_event){.type = BLE_GAP_EVENT_REPEAT_PAIRING}, s_conn_arg),
      BLE_GAP_REPEAT_PAIRING_IGNORE);
}

/* Operations */

PBL_TEST(bt_central, operations_need_a_connection_of_the_client) {
  const uint8_t value = 1;
  uint32_t conn;

  pbl_test_assert_eq(pbl_bt_central_read(&s_client, 99, 3), -ENOENT);

  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_strap, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &conn),
      0);
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), -ENOTCONN);
  prv_run();
  prv_connected(HANDLE, 0);

  /* Another client's */
  pbl_test_assert_eq(pbl_bt_central_client_add(&s_other), 0);
  pbl_test_assert_eq(pbl_bt_central_read(&s_other, conn, 3), -ENOENT);
  pbl_test_assert_eq(pbl_bt_central_write(&s_other, conn, 3, &value, 1, true), -ENOENT);

  /* Invalid ones */
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 0), -EINVAL);
  pbl_test_assert_eq(pbl_bt_central_write(&s_client, conn, 3, &value, 0, true), -EINVAL);
  pbl_test_assert_eq(pbl_bt_central_write(&s_client, conn, 3, &value, MTU, false), -EINVAL);
  pbl_test_assert_eq(pbl_bt_central_subscribe(&s_client, conn, 4, 3), -EINVAL);
}

PBL_TEST(bt_central, operations_run_one_at_a_time_in_order) {
  const uint32_t conn = prv_connect(HANDLE);
  const uint8_t cmd[] = {0xaa, 0xbb};
  const uint8_t value[] = {42, 7};

  s_num_events = 0;
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), 0);
  pbl_test_assert_eq(pbl_bt_central_write(&s_client, conn, 5, cmd, sizeof(cmd), true), 0);
  pbl_test_assert_eq(pbl_bt_central_subscribe(&s_client, conn, 6, BLE_GATT_CCCD_INDICATE), 0);
  pbl_test_assert_eq(pbl_bt_central_write(&s_client, conn, 5, cmd, sizeof(cmd), false), 0);
  prv_run();

  pbl_test_assert_eq(s_proc, PROC_READ);
  pbl_test_assert_eq(s_proc_handle, 3);
  prv_answer_attr(0, value, sizeof(value));
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_READ);
  pbl_test_assert_eq(prv_last()->ev.value.handle, 3);
  pbl_test_assert_eq(prv_last()->ev.value.len, sizeof(value));
  pbl_test_assert_mem_eq(prv_last()->data, value, sizeof(value));

  pbl_test_assert_eq(s_proc, PROC_WRITE);
  pbl_test_assert_eq(s_proc_handle, 5);
  pbl_test_assert_mem_eq(s_proc_data, cmd, sizeof(cmd));
  prv_answer_attr(BLE_HS_ATT_ERR(BLE_ATT_ERR_WRITE_NOT_PERMITTED), nullptr, 0);
  prv_expect(2);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_WRITTEN);
  pbl_test_assert_eq(prv_last()->ev.status, BLE_ATT_ERR_WRITE_NOT_PERMITTED);

  pbl_test_assert_eq(s_proc, PROC_WRITE);
  pbl_test_assert_eq(s_proc_handle, 6);
  pbl_test_assert_eq(s_proc_len, 2);
  pbl_test_assert_eq(s_proc_data[0], BLE_GATT_CCCD_INDICATE);
  pbl_test_assert_eq(s_num_no_rsp, 0);
  prv_answer_attr(0, nullptr, 0);
  pbl_test_assert_eq(s_events[2].ev.type, PBL_BT_CENTRAL_EVENT_SUBSCRIBED);
  pbl_test_assert_eq(s_events[2].ev.value.handle, 6);

  /* The write without response follows, and is told once the stack took it */
  pbl_test_assert_eq(s_num_no_rsp, 1);
  prv_expect(4);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_WRITTEN);
  pbl_test_assert_eq(prv_last()->ev.status, 0);
}

PBL_TEST(bt_central, operations_are_limited) {
  const uint32_t conn = prv_connect(HANDLE);

  for (int i = 0; i < CONFIG_BT_CENTRAL_MAX_QUEUED_OPS; i++) {
    pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), 0);
  }
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), -EBUSY);
}

PBL_TEST(bt_central, write_without_response_waits_for_buffers) {
  const uint32_t conn = prv_connect(HANDLE);
  const uint8_t cmd = 1;

  s_num_events = 0;
  s_no_rsp_rc = BLE_HS_ENOMEM;
  pbl_test_assert_eq(pbl_bt_central_write(&s_client, conn, 5, &cmd, 1, false), 0);
  prv_run();
  pbl_test_assert_eq(s_num_retries_armed, 1);
  prv_expect(0);

  s_no_rsp_rc = 0;
  s_retry_ev.fn(&s_retry_ev);
  prv_run();
  pbl_test_assert_eq(s_num_no_rsp, 1);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.status, 0);
}

PBL_TEST(bt_central, disconnection_answers_every_operation) {
  const uint32_t conn = prv_connect(HANDLE);

  s_num_events = 0;
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), 0);
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 4), 0);
  prv_run();
  pbl_test_assert_eq(s_proc, PROC_READ);

  /* The stack fails what runs first, then tells */
  prv_answer_attr(BLE_HS_ENOTCONN, nullptr, 0);
  prv_disconnected(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO));
  prv_expect(3);
  pbl_test_assert_eq(s_events[0].ev.type, PBL_BT_CENTRAL_EVENT_READ);
  pbl_test_assert_eq(s_events[0].ev.status, -ENOTCONN);
  pbl_test_assert_eq(s_events[1].ev.type, PBL_BT_CENTRAL_EVENT_READ);
  pbl_test_assert_eq(s_events[1].ev.value.handle, 4);
  pbl_test_assert_eq(s_events[1].ev.status, -ENOTCONN);
  pbl_test_assert_eq(s_events[2].ev.type, PBL_BT_CENTRAL_EVENT_DISCONNECTED);
  pbl_test_assert_eq(s_events[2].ev.reason, BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO));
}

PBL_TEST(bt_central, notifications) {
  const uint32_t conn = prv_connect(HANDLE);
  const uint8_t bpm[] = {0x00, 72};

  s_num_events = 0;
  s_conn_cb(
      &(struct ble_gap_event){
        .type = BLE_GAP_EVENT_NOTIFY_RX,
        .notify_rx =
            {.conn_handle = HANDLE,
             .attr_handle = 0x12,
             .indication = 0,
             .om = prv_mbuf(bpm, sizeof(bpm))},
      },
      s_conn_arg);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_NOTIFIED);
  pbl_test_assert_eq(prv_last()->ev.conn, conn);
  pbl_test_assert_eq(prv_last()->ev.value.handle, 0x12);
  pbl_test_assert(!prv_last()->ev.value.indication);
  pbl_test_assert_mem_eq(prv_last()->data, bpm, sizeof(bpm));

  /* Of a connection that is not the subsystem's */
  s_conn_cb(
      &(struct ble_gap_event){
        .type = BLE_GAP_EVENT_NOTIFY_RX,
        .notify_rx = {.conn_handle = HANDLE_2, .om = prv_mbuf(bpm, sizeof(bpm))},
      },
      s_conn_arg);
  prv_expect(1);
}

/* Discovery */

static void prv_answer_svc(uint16_t start, uint16_t end) {
  ble_gatt_disc_svc_fn *cb = s_proc_cb;
  void *arg = s_proc_arg;

  pbl_test_assert_eq(s_proc, PROC_SVC);
  s_proc = PROC_NONE;
  if (start != 0U) {
    const struct ble_gatt_svc svc = {.start_handle = start, .end_handle = end};

    cb(HANDLE, &(struct ble_gatt_error){.status = 0}, &svc, arg);
  }
  cb(HANDLE, &(struct ble_gatt_error){.status = BLE_HS_EDONE}, nullptr, arg);
  prv_run();
}

static void prv_chr(uint16_t def, uint16_t uuid, uint8_t props) {
  struct ble_gatt_chr chr = {.def_handle = def, .val_handle = def + 1, .properties = props};

  chr.uuid.u16 = (ble_uuid16_t)BLE_UUID16_INIT(uuid);
  pbl_test_assert_eq(s_proc, PROC_CHRS);
  ((ble_gatt_chr_fn *)s_proc_cb)(HANDLE, &(struct ble_gatt_error){.status = 0}, &chr, s_proc_arg);
}

static void prv_chrs_done(void) {
  ble_gatt_chr_fn *cb = s_proc_cb;

  s_proc = PROC_NONE;
  cb(HANDLE, &(struct ble_gatt_error){.status = BLE_HS_EDONE}, nullptr, s_proc_arg);
  prv_run();
}

static void prv_answer_dscs(uint16_t cccd) {
  ble_gatt_dsc_fn *cb = s_proc_cb;
  void *arg = s_proc_arg;
  const uint16_t chr = s_proc_handle;

  pbl_test_assert_eq(s_proc, PROC_DSCS);
  s_proc = PROC_NONE;
  if (cccd != 0U) {
    struct ble_gatt_dsc dsc = {.handle = cccd};

    dsc.uuid.u16 = (ble_uuid16_t)BLE_UUID16_INIT(0x2902);
    cb(HANDLE, &(struct ble_gatt_error){.status = 0}, chr, &dsc, arg);
  }
  cb(HANDLE, &(struct ble_gatt_error){.status = BLE_HS_EDONE}, chr, nullptr, arg);
  prv_run();
}

PBL_TEST(bt_central, discover) {
  const uint32_t conn = prv_connect(HANDLE);
  ble_uuid_any_t svc = {.u16 = BLE_UUID16_INIT(0x180d)};
  ble_uuid_any_t chrs[3] = {
    {.u16 = BLE_UUID16_INIT(0x2a37)}, /* Measurement: notifies */
    {.u16 = BLE_UUID16_INIT(0x2a38)}, /* Body sensor location: read */
    {.u16 = BLE_UUID16_INIT(0x2a99)}, /* Not there */
  };

  s_num_events = 0;
  pbl_test_assert_eq(pbl_bt_central_discover(&s_client, conn, &svc, chrs, 3), 0);
  prv_run();
  prv_answer_svc(SVC_START, SVC_END);

  prv_chr(0x11, 0x2a37, BLE_GATT_CHR_PROP_NOTIFY);
  prv_chr(0x14, 0x2a38, BLE_GATT_CHR_PROP_READ);
  prv_chr(0x16, 0x2a39, BLE_GATT_CHR_PROP_WRITE);
  prv_chrs_done();

  /* Only what notifies is looked at, up to the next characteristic */
  pbl_test_assert_eq(s_proc_handle, 0x12);
  pbl_test_assert_eq(s_proc_end, 0x13);
  prv_answer_dscs(0x13);

  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_DISCOVERED);
  pbl_test_assert_eq(prv_last()->ev.status, 0);
  pbl_test_assert_eq(prv_last()->ev.disc.num_chrs, 3);
  pbl_test_assert_eq(prv_last()->chrs[0].val_handle, 0x12);
  pbl_test_assert_eq(prv_last()->chrs[0].cccd_handle, 0x13);
  pbl_test_assert_eq(prv_last()->chrs[0].properties, BLE_GATT_CHR_PROP_NOTIFY);
  pbl_test_assert_eq(prv_last()->chrs[1].val_handle, 0x15);
  pbl_test_assert_eq(prv_last()->chrs[1].cccd_handle, 0);
  pbl_test_assert_eq(prv_last()->chrs[2].val_handle, 0);
  pbl_test_assert_eq(s_proc, PROC_NONE);
}

PBL_TEST(bt_central, discover_last_characteristic_ends_with_the_service) {
  const uint32_t conn = prv_connect(HANDLE);
  ble_uuid_any_t svc = {.u16 = BLE_UUID16_INIT(0x180d)};
  ble_uuid_any_t chr = {.u16 = BLE_UUID16_INIT(0x2a37)};

  s_num_events = 0;
  pbl_test_assert_eq(pbl_bt_central_discover(&s_client, conn, &svc, &chr, 1), 0);
  prv_run();
  prv_answer_svc(SVC_START, SVC_END);
  prv_chr(0x11, 0x2a37, BLE_GATT_CHR_PROP_INDICATE);
  prv_chrs_done();
  pbl_test_assert_eq(s_proc_end, SVC_END);
  prv_answer_dscs(0);
  pbl_test_assert_eq(prv_last()->ev.status, 0);
  pbl_test_assert_eq(prv_last()->chrs[0].cccd_handle, 0);
}

PBL_TEST(bt_central, discover_missing_service) {
  const uint32_t conn = prv_connect(HANDLE);
  ble_uuid_any_t svc = {.u16 = BLE_UUID16_INIT(0x180d)};
  ble_uuid_any_t chr = {.u16 = BLE_UUID16_INIT(0x2a37)};

  s_num_events = 0;
  pbl_test_assert_eq(pbl_bt_central_discover(&s_client, conn, &svc, &chr, 1), 0);
  prv_run();
  prv_answer_svc(0, 0);
  prv_expect(1);
  pbl_test_assert_eq(prv_last()->ev.status, -ENOENT);
  pbl_test_assert_eq(prv_last()->chrs[0].val_handle, 0);

  /* The next operation runs */
  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), 0);
  prv_run();
  pbl_test_assert_eq(s_proc, PROC_READ);
}

PBL_TEST(bt_central, discover_checks_its_params) {
  const uint32_t conn = prv_connect(HANDLE);
  ble_uuid_any_t svc = {.u16 = BLE_UUID16_INIT(0x180d)};
  ble_uuid_any_t chrs[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS + 1] = {0};

  pbl_test_assert_eq(pbl_bt_central_discover(&s_client, conn, &svc, chrs, 0), -EINVAL);
  pbl_test_assert_eq(
      pbl_bt_central_discover(&s_client, conn, &svc, chrs, PBL_BT_CENTRAL_MAX_DISCOVER_CHRS + 1),
      -EINVAL);
  pbl_test_assert_eq(pbl_bt_central_discover(&s_client, conn, nullptr, chrs, 1), -EINVAL);
}

/* Releasing */

PBL_TEST(bt_central, release_drops_everything_silently) {
  struct pbl_bt_central_scan_params params = {0};
  uint32_t conn = prv_connect(HANDLE);

  pbl_test_assert_eq(pbl_bt_central_read(&s_client, conn, 3), 0);
  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  prv_run();
  pbl_test_assert(s_scanning);
  s_num_events = 0;

  pbl_bt_central_client_release(&s_client);
  prv_run();
  pbl_test_assert(!s_scanning);
  pbl_test_assert_eq(s_num_terminates, 1);
  pbl_test_assert_eq(s_terminated, HANDLE);

  prv_answer_attr(BLE_HS_ENOTCONN, nullptr, 0);
  prv_disconnected(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_LOCAL));
  prv_expect(0);

  /* The slot is free again */
  pbl_test_assert_eq(pbl_bt_central_client_add(&s_client), 0);
  conn = prv_connect(HANDLE_2);
  pbl_test_assert(conn != 0U);
}

PBL_TEST(bt_central, stop_ends_everything_and_tells) {
  struct pbl_bt_central_scan_params params = {0};
  const uint32_t conn = prv_connect(HANDLE);
  uint32_t queued;

  pbl_test_assert_eq(pbl_bt_central_scan_start(&s_client, &params), 0);
  pbl_test_assert_eq(
      pbl_bt_central_connect(&s_client, &s_car, 0, PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED, &queued),
      0);
  s_num_events = 0;

  pbl_bt_central_client_stop(&s_client);
  /* The scan and the connection waiting for its turn, at once */
  prv_expect(2);
  pbl_test_assert_eq(s_events[0].ev.type, PBL_BT_CENTRAL_EVENT_SCAN_STOPPED);
  pbl_test_assert_eq(s_events[1].ev.type, PBL_BT_CENTRAL_EVENT_CONNECTED);
  pbl_test_assert_eq(s_events[1].ev.conn, queued);
  pbl_test_assert_eq(s_events[1].ev.status, -ECANCELED);
  prv_run();
  pbl_test_assert(!s_scanning);
  pbl_test_assert_eq(s_num_terminates, 1);
  pbl_test_assert_eq(s_terminated, HANDLE);

  /* The connection, once down */
  prv_disconnected(HANDLE, BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_LOCAL));
  prv_expect(3);
  pbl_test_assert_eq(prv_last()->ev.type, PBL_BT_CENTRAL_EVENT_DISCONNECTED);
  pbl_test_assert_eq(prv_last()->ev.conn, conn);

  /* The client goes on */
  pbl_test_assert(prv_connect(HANDLE_2) != 0U);
}

PBL_TEST(bt_central, ad_find) {
  static const uint8_t s_data[] = {2, 0x01, 0x06, 3, 0x03, 0x0d, 0x18, 0, 9, 9};
  uint8_t len;
  const uint8_t *field;

  field = pbl_bt_central_ad_find(s_data, sizeof(s_data), 0x03, &len);
  pbl_test_assert(field == &s_data[5]);
  pbl_test_assert_eq(len, 2);

  /* Nothing past a zero length, nor past the end */
  pbl_test_assert(pbl_bt_central_ad_find(s_data, sizeof(s_data), 0x09, &len) == nullptr);
  pbl_test_assert(pbl_bt_central_ad_find(s_data, 4, 0x03, &len) == nullptr);
  pbl_test_assert(pbl_bt_central_ad_find(nullptr, 4, 0x03, &len) == nullptr);
}
