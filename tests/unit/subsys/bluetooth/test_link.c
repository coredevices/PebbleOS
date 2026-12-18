/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/link/peer.h"
#include "bluetooth/link/reconnect.h"

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/link.h>
#include <pbl/kernel/work.h>

#include <host/ble_br_gap.h>
#include <host/ble_hs.h>
#include <pbl_test.h>

/* The host takes two links here */
static_assert(MYNEWT_VAL(BLE_BREDR_MAX_CONNECTIONS) == 2, "links");

#define HANDLE_A 0x0010
#define HANDLE_B 0x0011

static const uint8_t s_a[PBL_BT_LINK_ADDR_LEN] = {1, 1, 1, 1, 1, 1};
static const uint8_t s_b[PBL_BT_LINK_ADDR_LEN] = {2, 2, 2, 2, 2, 2};
static const uint8_t s_c[PBL_BT_LINK_ADDR_LEN] = {3, 3, 3, 3, 3, 3};

/* The host */

static ble_br_gap_event_fn *s_gap_fn;
static uint8_t s_scan_mode;
static uint8_t s_paged[16][PBL_BT_LINK_ADDR_LEN];
static unsigned int s_pages;
static uint16_t s_terminated[4];
static unsigned int s_terminations;
static uint16_t s_sniffed[8];
static unsigned int s_sniffs;
static uint16_t s_sniff_exited;
static unsigned int s_sniff_exits;
static unsigned int s_securings;

void ble_br_gap_set_event_cb(ble_br_gap_event_fn *cb, void *cb_arg) {
  s_gap_fn = cb;
}

bool ble_br_gap_supported(void) {
  return true;
}

int ble_br_gap_set_scan_mode(uint8_t mode) {
  s_scan_mode = mode;
  return 0;
}

/* The host runs what it is asked to in place: the tests are its thread */
int ble_br_gap_call(ble_br_gap_call_fn *fn, void *arg) {
  return fn(arg);
}

static bool s_pairable;

int ble_br_gap_set_pairable(bool pairable) {
  s_pairable = pairable;
  return 0;
}

/* What the host answers to the next request for a connection */
static int s_connect_rc;

int ble_br_gap_connect(const uint8_t *addr) {
  pbl_test_assert(s_pages < 16U);
  memcpy(s_paged[s_pages++], addr, PBL_BT_LINK_ADDR_LEN);
  return s_connect_rc;
}

int ble_br_gap_terminate(uint16_t conn_handle, uint8_t hci_reason) {
  pbl_test_assert(s_terminations < 4U);
  s_terminated[s_terminations++] = conn_handle;
  return 0;
}

int ble_br_gap_sniff(uint16_t conn_handle, uint16_t min_interval, uint16_t max_interval,
                     uint16_t attempt, uint16_t timeout) {
  pbl_test_assert(s_sniffs < 8U);
  s_sniffed[s_sniffs++] = conn_handle;
  return 0;
}

int ble_br_gap_exit_sniff(uint16_t conn_handle) {
  s_sniff_exited = conn_handle;
  s_sniff_exits++;
  return 0;
}

int ble_br_gap_security_initiate(uint16_t conn_handle) {
  s_securings++;
  return 0;
}

/* The peer to go back to */

static bool s_last_known;

static uint8_t s_kept[PBL_BT_LINK_ADDR_LEN];

int pbl_bt_link__peer_set_last(const uint8_t *addr) {
  memcpy(s_kept, addr, sizeof(s_kept));
  return 0;
}

bool pbl_bt_link__peer_choose(uint8_t *addr) {
  if (s_last_known) {
    memcpy(addr, s_a, PBL_BT_LINK_ADDR_LEN);
  }
  return s_last_known;
}

/* The work queue: a work that is due runs when the test says so */

struct pbl_workq pbl_sys_workq;

static struct {
  struct pbl_delayed_work *work;
  pbl_work_fn_t fn;
  bool due;
} s_works[5];
static unsigned int s_work_count;

static unsigned int prv_work(struct pbl_delayed_work *dwork) {
  for (unsigned int i = 0U; i < s_work_count; i++) {
    if (s_works[i].work == dwork) {
      return i;
    }
  }
  pbl_test_fail("unknown work");
  return 0U;
}

void pbl_delayed_work_init(struct pbl_delayed_work *dwork, pbl_work_fn_t fn) {
  pbl_test_assert(s_work_count < 5U);
  s_works[s_work_count].work = dwork;
  s_works[s_work_count].fn = fn;
  s_works[s_work_count].due = false;
  s_work_count++;
}

bool pbl_delayed_work_reschedule(struct pbl_workq *q, struct pbl_delayed_work *dwork,
                                 pbl_timeout_t delay) {
  s_works[prv_work(dwork)].due = true;
  return true;
}

bool pbl_delayed_work_cancel(struct pbl_delayed_work *dwork) {
  s_works[prv_work(dwork)].due = false;
  return true;
}

bool pbl_delayed_work_is_pending(const struct pbl_delayed_work *dwork) {
  return s_works[prv_work((struct pbl_delayed_work *)dwork)].due;
}

/* Runs the works that are due: the waits of every link are over. */
static void prv_time_passes(void) {
  for (unsigned int i = 0U; i < s_work_count; i++) {
    if (s_works[i].due) {
      s_works[i].due = false;
      s_works[i].fn(&s_works[i].work->work);
    }
  }
}

/* The events */

static struct {
  enum pbl_bt_link_event_type type;
  uint8_t addr[PBL_BT_LINK_ADDR_LEN];
  uint16_t conn_handle;
  bool on;
} s_events[32];
static unsigned int s_event_count;

static void prv_link_event(const struct pbl_bt_link_event *event, void *arg) {
  pbl_test_assert(s_event_count < 32U);
  s_events[s_event_count].type = event->type;
  s_events[s_event_count].on =
      event->type == PBL_BT_LINK_EVENT_DISCOVERABLE && event->discoverable.on;
  s_events[s_event_count].conn_handle = event->conn_handle;
  if (event->addr != nullptr) {
    memcpy(s_events[s_event_count].addr, event->addr, PBL_BT_LINK_ADDR_LEN);
  }
  s_event_count++;
}

static void prv_expect_event(enum pbl_bt_link_event_type type, const uint8_t *addr) {
  pbl_test_assert(s_event_count > 0U);
  pbl_test_assert_eq(s_events[s_event_count - 1U].type, type);
  pbl_test_assert_mem_eq(s_events[s_event_count - 1U].addr, addr, PBL_BT_LINK_ADDR_LEN);
}

static struct pbl_bt_link_listener s_listener = {.fn = prv_link_event};

static void prv_connected(const uint8_t *addr, uint16_t handle, int status) {
  struct ble_br_gap_event event = {
    .type = BLE_BR_GAP_EVENT_CONNECT,
    .connect = {.status = status, .conn_handle = handle},
  };

  memcpy(event.connect.addr, addr, PBL_BT_LINK_ADDR_LEN);
  s_gap_fn(&event, nullptr);
}

static void prv_disconnected(uint16_t handle, uint8_t hci_reason) {
  const struct ble_br_gap_event event = {
    .type = BLE_BR_GAP_EVENT_DISCONNECT,
    .disconnect = {.conn_handle = handle, .reason = BLE_HS_HCI_ERR(hci_reason)},
  };

  s_gap_fn(&event, nullptr);
}

static void prv_encryption_failed(uint16_t handle, int status) {
  const struct ble_br_gap_event event = {
    .type = BLE_BR_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.status = status, .conn_handle = handle},
  };

  s_gap_fn(&event, nullptr);
}

static void prv_mode(uint16_t handle, bool sniff, uint16_t interval) {
  const struct ble_br_gap_event event = {
    .type = BLE_BR_GAP_EVENT_MODE_CHANGE,
    .mode_change = {.conn_handle = handle, .sniff = sniff, .interval = interval},
  };

  s_gap_fn(&event, nullptr);
}

static unsigned int prv_count_events(enum pbl_bt_link_event_type type) {
  unsigned int count = 0U;

  for (unsigned int i = 0U; i < s_event_count; i++) {
    if (s_events[i].type == type) {
      count++;
    }
  }

  return count;
}

static void prv_encrypted(uint16_t handle) {
  const struct ble_br_gap_event event = {
    .type = BLE_BR_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.conn_handle = handle, .encrypted = true},
  };

  s_gap_fn(&event, nullptr);
}

static bool s_running_timer[PBL_ANALYTICS_KEY_COUNT];
static int s_count[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_timer_start(enum pbl_analytics_key key) {
  s_running_timer[key] = true;
}

void sys_pbl_analytics_timer_stop(enum pbl_analytics_key key) {
  s_running_timer[key] = false;
}

void sys_pbl_analytics_add(enum pbl_analytics_key key, int32_t amount) {
  s_count[key] += amount;
}

PBL_TEST_SETUP(link) {
  memset(s_count, 0, sizeof(s_count));
  memset(s_running_timer, 0, sizeof(s_running_timer));
  s_pages = 0U;
  s_terminations = 0U;
  s_sniffs = 0U;
  s_event_count = 0U;
  s_sniff_exits = 0U;
  s_securings = 0U;
  s_last_known = false;
  s_scan_mode = 0xffU;
  s_connect_rc = 0;

  /* Leaves what an earlier case set up */
  if (s_gap_fn != nullptr) {
    (void)pbl_bt_link_disconnect(nullptr);
    prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
    prv_disconnected(HANDLE_B, BLE_ERR_CONN_TERM_LOCAL);
    (void)pbl_bt_link_set_discoverable(false);
    s_terminations = 0U;
    s_event_count = 0U;
  } else {
    pbl_bt_link_listener_register(&s_listener);
  }
  s_work_count = 0U;
  pbl_bt_link_init(nullptr, nullptr);
}

PBL_TEST_TEARDOWN(link) {
}

PBL_TEST(link, goes_back_to_the_last_peer_at_start) {
  s_last_known = true;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);

  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE);
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_mem_eq(s_paged[0], s_a, PBL_BT_LINK_ADDR_LEN);
  prv_expect_event(PBL_BT_LINK_EVENT_CONNECTING, s_a);
}

PBL_TEST(link, only_listens_at_start_without_a_peer) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);

  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE);
  pbl_test_assert_eq(s_pages, 0);
  pbl_test_assert_eq(s_event_count, 0);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), -ENOENT);
}

PBL_TEST(link, tells_which_link_an_event_is_about) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);

  prv_connected(s_a, HANDLE_A, 0);
  prv_expect_event(PBL_BT_LINK_EVENT_UP, s_a);
  pbl_test_assert_eq(s_events[s_event_count - 1U].conn_handle, HANDLE_A);

  prv_connected(s_b, HANDLE_B, 0);
  prv_expect_event(PBL_BT_LINK_EVENT_UP, s_b);
  pbl_test_assert_eq(s_events[s_event_count - 1U].conn_handle, HANDLE_B);

  prv_encrypted(HANDLE_B);
  prv_expect_event(PBL_BT_LINK_EVENT_ENCRYPTED, s_b);

  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  prv_expect_event(PBL_BT_LINK_EVENT_DOWN, s_a);
}

PBL_TEST(link, listens_while_the_host_takes_another_link) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);

  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE);

  prv_connected(s_b, HANDLE_B, 0);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_NONE);

  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE);
}

PBL_TEST(link, is_only_discoverable_while_it_listens) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE | BLE_BR_GAP_SCAN_INQUIRY);
  pbl_test_assert(pbl_bt_link_is_discoverable());

  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_NONE);
  pbl_test_assert(pbl_bt_link_is_discoverable());

  prv_disconnected(HANDLE_B, BLE_ERR_CONN_TERM_LOCAL);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE | BLE_BR_GAP_SCAN_INQUIRY);
}

PBL_TEST(link, goes_back_to_a_lost_peer_and_keeps_the_other) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);

  prv_disconnected(HANDLE_A, BLE_ERR_CONN_SPVN_TMO);
  pbl_test_assert_eq(s_pages, 0);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(!status.up);
  pbl_test_assert(status.reconnecting);

  prv_time_passes();
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_mem_eq(s_paged[0], s_a, PBL_BT_LINK_ADDR_LEN);

  /* No answer: again later, and the other link is as it was */
  prv_connected(s_a, 0, BLE_HS_HCI_ERR(BLE_ERR_PAGE_TMO));
  prv_time_passes();
  pbl_test_assert_eq(s_pages, 2);
  pbl_test_assert_mem_eq(s_paged[1], s_a, PBL_BT_LINK_ADDR_LEN);

  pbl_test_assert_eq(pbl_bt_link_get_status(s_b, &status), 0);
  pbl_test_assert(status.up);
  pbl_test_assert(!status.reconnecting);
  pbl_test_assert_eq(status.conn_handle, HANDLE_B);
}

PBL_TEST(link, forgets_a_peer_that_left_by_itself_for_good) {
  uint8_t peers[2][PBL_BT_LINK_ADDR_LEN];
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);
  pbl_test_assert_eq(pbl_bt_link_get_peers(peers, 2), 2);

  /* Ended here: no going back */
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);

  pbl_test_assert_eq(pbl_bt_link_get_peers(peers, 2), 1);
  pbl_test_assert_mem_eq(peers[0], s_b, PBL_BT_LINK_ADDR_LEN);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), -ENOENT);
}

PBL_TEST(link, refuses_a_peer_when_every_link_is_up) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);

  pbl_test_assert_eq(pbl_bt_link_connect(s_c), -EBUSY);
  pbl_test_assert_eq(s_pages, 0);
}

PBL_TEST(link, gives_the_place_of_a_peer_it_waits_for_to_one_asked_for) {
  uint8_t peers[2][PBL_BT_LINK_ADDR_LEN];

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_SPVN_TMO);

  pbl_test_assert_eq(pbl_bt_link_connect(s_c), 0);

  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_mem_eq(s_paged[0], s_c, PBL_BT_LINK_ADDR_LEN);
  /* The wait for the first peer is over with it */
  prv_time_passes();
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_eq(pbl_bt_link_get_peers(peers, 2), 2);
}

PBL_TEST(link, connects_the_services_of_a_peer_that_is_there) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);

  pbl_test_assert_eq(pbl_bt_link_connect(s_a), 0);

  pbl_test_assert_eq(s_pages, 0);
  prv_expect_event(PBL_BT_LINK_EVENT_SERVICES, s_a);
}

PBL_TEST(link, disconnects_one_peer_or_all) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);

  pbl_test_assert_eq(pbl_bt_link_disconnect(s_b), 0);
  pbl_test_assert_eq(s_terminations, 1);
  pbl_test_assert_eq(s_terminated[0], HANDLE_B);
  pbl_test_assert_eq(pbl_bt_link_disconnect(s_c), -ENOTCONN);

  pbl_test_assert_eq(pbl_bt_link_disconnect(nullptr), 0);
  pbl_test_assert_eq(s_terminations, 3);
}

PBL_TEST(link, neither_listens_nor_stays_connected_once_stopped) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  prv_connected(s_a, HANDLE_A, 0);

  pbl_test_assert_eq(pbl_bt_link_stop(), 0);

  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_NONE);
  pbl_test_assert(!pbl_bt_link_is_discoverable());
  pbl_test_assert_eq(s_terminations, 1);
  pbl_test_assert_eq(s_terminated[0], HANDLE_A);

  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  prv_time_passes();
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_NONE);
  pbl_test_assert_eq(s_pages, 0);

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE);
}

PBL_TEST(link, stops_going_back_to_a_peer_it_disconnects_from) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_SPVN_TMO);

  pbl_test_assert_eq(pbl_bt_link_disconnect(s_a), 0);

  prv_time_passes();
  pbl_test_assert_eq(s_pages, 0);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), -ENOENT);
  pbl_test_assert_eq(pbl_bt_link_disconnect(s_a), -ENOTCONN);
}

PBL_TEST(link, puts_each_idle_link_in_sniff_mode_but_a_busy_one) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);
  pbl_bt_link_set_busy(s_a, true);

  prv_time_passes();

  pbl_test_assert_eq(s_sniffs, 1);
  pbl_test_assert_eq(s_sniffed[0], HANDLE_B);

  pbl_bt_link_set_busy(s_a, false);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 2);
  pbl_test_assert_eq(s_sniffed[1], HANDLE_A);
}

PBL_TEST(link, tells_the_peer_to_go_back_to_without_a_link) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_b, HANDLE_B, 0);
  prv_disconnected(HANDLE_B, BLE_ERR_CONN_TERM_LOCAL);

  pbl_test_assert_eq(pbl_bt_link_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.up);
  pbl_test_assert_mem_eq(status.addr, s_b, PBL_BT_LINK_ADDR_LEN);

  /* Which is the one a connection without an address goes to */
  pbl_test_assert_eq(pbl_bt_link_connect(nullptr), 0);
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_mem_eq(s_paged[0], s_b, PBL_BT_LINK_ADDR_LEN);
}

PBL_TEST(link, connects_the_services_when_asked_again_while_it_pages) {
  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(s_pages, 1);

  /* The host has the page in course: nothing more to ask it */
  pbl_test_assert_eq(pbl_bt_link_connect(nullptr), 0);
  pbl_test_assert_eq(s_pages, 1);

  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 1);
}

PBL_TEST(link, takes_a_connection_the_peer_sets_up_for_its_page) {
  struct pbl_bt_link_status status;

  s_last_known = true;
  s_connect_rc = BLE_HS_EALREADY;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(status.reconnecting);

  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 1);
}

PBL_TEST(link, connects_the_services_of_a_peer_that_came_back_without_them) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_SPVN_TMO);

  /* Back by itself, before the device paged it */
  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 0);

  prv_time_passes();
  pbl_test_assert_eq(s_pages, 0);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 1);
}

PBL_TEST(link, stops_going_back_to_a_peer_it_cannot_trust) {
  struct pbl_bt_link_status status;

  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);

  prv_encryption_failed(HANDLE_A, BLE_HS_HCI_ERR(BLE_ERR_PINKEY_MISSING));

  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(!status.reconnecting);
  prv_time_passes();
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 1);

  /* It stays the last one: whoever answered may not have been the peer */
  prv_expect_event(PBL_BT_LINK_EVENT_UNTRUSTED, s_a);
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  pbl_test_assert_eq(pbl_bt_link_get_status(nullptr, &status), 0);
  pbl_test_assert(!status.reconnecting);
}

PBL_TEST(link, a_short_encryption_key_is_not_a_lost_bond) {
  struct pbl_bt_link_status status;

  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);

  prv_encryption_failed(HANDLE_A, BLE_HS_EENCRYPT_KEY_SZ);

  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_UNTRUSTED), 0);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(status.reconnecting);
}

PBL_TEST(link, secures_again_a_link_that_failed_to_get_encrypted_otherwise) {
  struct pbl_bt_link_status status;

  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert_eq(s_securings, 1);

  prv_encryption_failed(HANDLE_A, BLE_HS_HCI_ERR(BLE_ERR_LMP_LL_RSP_TMO));

  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_UNTRUSTED), 0);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(status.reconnecting);

  /* Over the link that stayed */
  prv_time_passes();
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 2);
  pbl_test_assert_eq(s_securings, 2);

  prv_encrypted(HANDLE_A);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(status.encrypted);
  pbl_test_assert(!status.reconnecting);
}

PBL_TEST(link, keeps_the_peer_whose_link_gets_encrypted_as_the_last_one) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_connected(s_b, HANDLE_B, 0);
  prv_encrypted(HANDLE_A);
  pbl_test_assert_mem_eq(s_kept, s_a, PBL_BT_LINK_ADDR_LEN);

  pbl_test_assert_eq(pbl_bt_link_get_status(nullptr, &status), 0);
  pbl_test_assert_mem_eq(status.addr, s_a, PBL_BT_LINK_ADDR_LEN);
  pbl_test_assert(status.encrypted);
}

PBL_TEST(link, takes_the_peer_of_a_new_link_key_as_the_one_to_go_back_to) {
  struct ble_br_gap_event event = {.type = BLE_BR_GAP_EVENT_LINK_KEY};
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);

  /* As when a pairing over another transport gave the key */
  memcpy(event.link_key.addr, s_b, PBL_BT_LINK_ADDR_LEN);
  s_gap_fn(&event, nullptr);

  pbl_test_assert_eq(pbl_bt_link_get_status(nullptr, &status), 0);
  pbl_test_assert_mem_eq(status.addr, s_b, PBL_BT_LINK_ADDR_LEN);
  pbl_test_assert_eq(pbl_bt_link_connect(nullptr), 0);
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_mem_eq(s_paged[0], s_b, PBL_BT_LINK_ADDR_LEN);

  /* Not while there is a link, whose peer stays the one */
  prv_connected(s_b, HANDLE_B, 0);
  memcpy(event.link_key.addr, s_c, PBL_BT_LINK_ADDR_LEN);
  s_gap_fn(&event, nullptr);
  pbl_test_assert_eq(pbl_bt_link_get_status(nullptr, &status), 0);
  pbl_test_assert_mem_eq(status.addr, s_b, PBL_BT_LINK_ADDR_LEN);
}

PBL_TEST(link, ends_a_link_that_a_page_it_gave_up_still_brings) {
  struct pbl_bt_link_status status;

  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(s_pages, 1);

  pbl_test_assert_eq(pbl_bt_link_disconnect(s_a), 0);
  pbl_test_assert_eq(s_terminations, 0);

  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert_eq(s_terminations, 1);
  pbl_test_assert_eq(s_terminated[0], HANDLE_A);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_SERVICES), 0);

  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  prv_time_passes();
  pbl_test_assert_eq(s_pages, 1);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), -ENOENT);
}

PBL_TEST(link, gives_up_a_peer_that_does_not_answer_at_start) {
  struct pbl_bt_link_status status;

  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);

  for (unsigned int i = 0U; i < RECONNECT_ATTEMPTS + 4U; i++) {
    prv_connected(s_a, 0, BLE_HS_HCI_ERR(BLE_ERR_PAGE_TMO));
    prv_time_passes();
  }

  pbl_test_assert_eq(s_pages, 1U + RECONNECT_ATTEMPTS);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_FAILED), RECONNECT_ATTEMPTS + 4U);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), -ENOENT);
}

PBL_TEST(link, goes_back_to_a_peer_that_ended_the_link) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_disconnected(HANDLE_A, BLE_ERR_REM_USER_CONN_TERM);

  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(status.reconnecting);
  prv_time_passes();
  pbl_test_assert_eq(s_pages, 1);

  /* The sequence is over once the link it asked for is encrypted */
  prv_connected(s_a, HANDLE_A, 0);
  prv_expect_event(PBL_BT_LINK_EVENT_SERVICES, s_a);
  prv_encrypted(HANDLE_A);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(!status.reconnecting);
}

PBL_TEST(link, asks_a_peer_that_sniffs_too_often_again_a_few_times) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);

  for (unsigned int i = 0U; i < 3U; i++) {
    prv_mode(HANDLE_A, true, 50U);
    pbl_test_assert_eq(s_sniff_exits, i + 1U);
    pbl_test_assert_eq(s_sniff_exited, HANDLE_A);
    prv_mode(HANDLE_A, false, 0U);
    prv_time_passes();
    pbl_test_assert_eq(s_sniffs, i + 1U);
  }

  /* Then the peer has its way */
  prv_mode(HANDLE_A, true, 50U);
  pbl_test_assert_eq(s_sniff_exits, 3);
  prv_expect_event(PBL_BT_LINK_EVENT_MODE, s_a);

  /* An interval that is long enough stays */
  prv_connected(s_b, HANDLE_B, 0);
  prv_mode(HANDLE_B, true, 800U);
  pbl_test_assert_eq(s_sniff_exits, 3);
}

PBL_TEST(link, stays_active_until_every_client_is_done) {
  struct pbl_bt_link_status status;

  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);

  pbl_bt_link_set_busy(s_a, true);
  pbl_bt_link_set_busy(s_a, true);
  pbl_bt_link_set_busy(s_a, false);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 0);

  pbl_bt_link_set_busy(s_a, false);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 1);
  prv_mode(HANDLE_A, true, 800U);

  /* One more than was asked for counts for nothing */
  pbl_bt_link_set_busy(s_a, false);
  pbl_bt_link_set_busy(s_a, true);
  pbl_test_assert_eq(s_sniff_exits, 1);
  prv_mode(HANDLE_A, false, 0U);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 1);

  /* Neither does what a link that ended was asked */
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  prv_connected(s_a, HANDLE_A, 0);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 2);
  pbl_test_assert_eq(pbl_bt_link_get_status(s_a, &status), 0);
  pbl_test_assert(status.up);
}

PBL_TEST(link, leaves_sniff_mode_for_a_client_that_cannot_wait) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  prv_connected(s_a, HANDLE_A, 0);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 1);
  prv_mode(HANDLE_A, true, 800U);
  pbl_test_assert_eq(s_sniff_exits, 0);

  pbl_bt_link_set_busy(s_a, true);
  pbl_test_assert_eq(s_sniff_exits, 1);
  pbl_test_assert_eq(s_sniff_exited, HANDLE_A);
  prv_mode(HANDLE_A, false, 0U);

  /* A peer that puts the link back is told again */
  prv_mode(HANDLE_A, true, 800U);
  pbl_test_assert_eq(s_sniff_exits, 2);
  prv_mode(HANDLE_A, false, 0U);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 1);

  pbl_bt_link_set_busy(s_a, false);
  prv_time_passes();
  pbl_test_assert_eq(s_sniffs, 2);
}

PBL_TEST(link, stops_being_discoverable_after_a_while) {
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  pbl_test_assert(s_events[s_event_count - 1U].type == PBL_BT_LINK_EVENT_DISCOVERABLE);
  pbl_test_assert(s_events[s_event_count - 1U].on);

  prv_time_passes();

  pbl_test_assert(!pbl_bt_link_is_discoverable());
  pbl_test_assert(!s_pairable);
  pbl_test_assert_eq(s_scan_mode, BLE_BR_GAP_SCAN_PAGE);
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_DISCOVERABLE), 2);
  pbl_test_assert(!s_events[s_event_count - 1U].on);

  /* Turned off by hand, the time that ran does nothing */
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(false), 0);
  prv_time_passes();
  pbl_test_assert_eq(prv_count_events(PBL_BT_LINK_EVENT_DISCOVERABLE), 4);

  /* A timeout already running when the time is started again does nothing */
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  pbl_test_assert(s_works[s_work_count - 1U].due);
  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  s_works[s_work_count - 1U].fn(&s_works[s_work_count - 1U].work->work);
  pbl_test_assert(pbl_bt_link_is_discoverable());
  prv_time_passes();
  pbl_test_assert(!pbl_bt_link_is_discoverable());
}

PBL_TEST(link, only_pairs_while_it_can_be_found) {
  s_pairable = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert(!s_pairable);

  pbl_test_assert_eq(pbl_bt_link_set_discoverable(true), 0);
  pbl_test_assert(s_pairable);

  pbl_test_assert_eq(pbl_bt_link_set_discoverable(false), 0);
  pbl_test_assert(!s_pairable);
}

PBL_TEST(link, tracks_radio_time_once_across_peers) {
  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_classic_scan_time_ms)]);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_classic_page_time_ms)]);
  pbl_test_assert_eq(s_count[PBL_ANALYTICS_KEY(bt_classic_page_count)], 1);
  prv_connected(s_a, HANDLE_A, 0);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_page_time_ms)]);
  prv_mode(HANDLE_A, true, 798);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_classic_sniff_time_ms)]);
  prv_connected(s_b, HANDLE_B, 0);
  pbl_test_assert_eq(s_count[PBL_ANALYTICS_KEY(bt_classic_connect_count)], 2);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_scan_time_ms)]);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_sniff_time_ms)]);
  prv_disconnected(HANDLE_B, BLE_ERR_CONN_TERM_LOCAL);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_classic_connected_time_ms)]);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_classic_sniff_time_ms)]);
  prv_disconnected(HANDLE_A, BLE_ERR_CONN_TERM_LOCAL);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_connected_time_ms)]);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_sniff_time_ms)]);
  pbl_test_assert_eq(pbl_bt_link_stop(), 0);
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_scan_time_ms)]);
}

PBL_TEST(link, counts_failed_page_after_cancellation) {
  s_last_known = true;
  pbl_test_assert_eq(pbl_bt_link_start(), 0);
  pbl_test_assert_eq(pbl_bt_link_stop(), 0);
  pbl_test_assert(s_running_timer[PBL_ANALYTICS_KEY(bt_classic_page_time_ms)]);
  prv_connected(s_a, 0, BLE_HS_HCI_ERR(BLE_ERR_PAGE_TMO));
  pbl_test_assert(!s_running_timer[PBL_ANALYTICS_KEY(bt_classic_page_time_ms)]);
  pbl_test_assert_eq(s_count[PBL_ANALYTICS_KEY(bt_classic_connect_failure_count)], 1);
}
