/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/gatts.h>
#include <pbl/bluetooth/id_addr.h>
#include <pbl/bluetooth/init.h>
#include <pbl/kernel/sem.h>

#include <host/ble_hs.h>
#include <host/ble_hs_stop.h>
#include <pbl_test.h>

struct ble_hs_cfg ble_hs_cfg;

/* What was called, in order */

static char s_calls[512];

static void prv_call(const char *name) {
  pbl_test_assert(strlen(s_calls) + strlen(name) + 2 < sizeof(s_calls));
  strcat(s_calls, name);
  strcat(s_calls, " ");
}

static void prv_expect_calls(const char *calls) {
  pbl_test_assert_str_eq(s_calls, calls);
  s_calls[0] = '\0';
}

/* The semaphores, which never block */

static struct {
  struct pbl_sem *sem;
  uint32_t count;
} s_sems[2];

static uint32_t *prv_sem_count(struct pbl_sem *sem) {
  for (size_t i = 0U; i < 2U; i++) {
    if (s_sems[i].sem == nullptr) {
      s_sems[i].sem = sem;
    }
    if (s_sems[i].sem == sem) {
      return &s_sems[i].count;
    }
  }
  pbl_test_fail("unknown semaphore");
  return nullptr;
}

void pbl_sem_give(struct pbl_sem *s) {
  *prv_sem_count(s) = 1U;
}

int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  uint32_t *count = prv_sem_count(s);

  if (*count == 0U) {
    return -EAGAIN;
  }
  *count = 0U;
  return 0;
}

/* The rest of the subsystem */

void pbl_bt__gattc_op_queue_init(void) {
  prv_call("op_queue_init");
}

void pbl_bt__store_init(void) {
  prv_call("store_init");
}

static uint8_t s_irk[16];

void pbl_bt__store_set_local_irk(const uint8_t irk[16]) {
  memcpy(s_irk, irk, sizeof(s_irk));
}

void pbl_bt__responsiveness_init(void) {
  prv_call("responsiveness_init");
}

void pbl_bt__adv_handle_sync(void) {
  prv_call("adv_sync");
}

static int s_add_services_rc;

int pbl_bt_gatts_add_services(void) {
  prv_call("add_services");
  return s_add_services_rc;
}

static int s_id_addr_rc;
static ble_addr_t s_id_addr;

int pbl_bt_id_addr_get(ble_addr_t *addr) {
  *addr = s_id_addr;
  return s_id_addr_rc;
}

/* The host */

void nimble_port_init(void) {
  prv_call("nimble_port_init");
}

void nimble_port_pbl_init(void) {
  prv_call("nimble_port_pbl_init");
}

void ble_svc_gap_init(void) {
  prv_call("gap_init");
}

void ble_svc_gatt_init(void) {
  prv_call("gatt_init");
}

int ble_gatts_reset(void) {
  prv_call("gatts_reset");
  return 0;
}

static int s_data_len_rc;

int ble_gap_write_sugg_def_data_len(uint16_t sugg_max_tx_octets, uint16_t sugg_max_tx_time) {
  pbl_test_assert_eq(sugg_max_tx_octets, 251);
  pbl_test_assert_eq(sugg_max_tx_time, 2120);
  return s_data_len_rc;
}

static int s_set_rnd_rc;
static uint8_t s_rnd[6];
static int s_num_set_rnd;

int ble_hs_id_set_rnd(const uint8_t *rnd_addr) {
  memcpy(s_rnd, rnd_addr, sizeof(s_rnd));
  s_num_set_rnd++;
  return s_set_rnd_rc;
}

static int s_ensure_addr_rc;

int ble_hs_util_ensure_addr(int prefer_random) {
  return s_ensure_addr_rc;
}

/* Whether the host synchronizes when started */
static bool s_syncs;

void ble_hs_sched_start(void) {
  prv_call("sched_start");
  if (s_syncs) {
    ble_hs_cfg.sync_cb();
  }
}

static int s_stop_rc;
/* Whether the host reports a stop it accepted */
static bool s_stops;

int ble_hs_stop(struct ble_hs_stop_listener *listener, ble_hs_stop_fn *fn, void *arg) {
  prv_call("hs_stop");
  if (s_stop_rc == 0 && s_stops) {
    fn(0, arg);
  }
  return s_stop_rc;
}

static const uint8_t s_test_irk[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

PBL_TEST_SETUP(bt_init) {
  memset(&ble_hs_cfg, 0, sizeof(ble_hs_cfg));
  s_calls[0] = '\0';
  s_add_services_rc = 0;
  s_id_addr_rc = -ENOENT;
  s_data_len_rc = 0;
  s_set_rnd_rc = 0;
  s_num_set_rnd = 0;
  s_ensure_addr_rc = 0;
  s_syncs = true;
  s_stop_rc = 0;
  s_stops = true;
  memset(s_irk, 0, sizeof(s_irk));

  pbl_bt_init();
  prv_expect_calls(
      "op_queue_init nimble_port_init store_init responsiveness_init "
      "nimble_port_pbl_init ");
}

PBL_TEST_TEARDOWN(bt_init) {
  s_stop_rc = 0;
  s_stops = true;
  pbl_test_assert_eq(pbl_bt_stop(), 0);
}

PBL_TEST(bt_init, start_and_stop) {
  pbl_test_assert(ble_hs_cfg.sync_cb != nullptr);
  pbl_test_assert(ble_hs_cfg.reset_cb != nullptr);

  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  prv_expect_calls("gap_init gatt_init add_services sched_start adv_sync ");
  pbl_test_assert_mem_eq(s_irk, s_test_irk, sizeof(s_irk));

  /* Started already */
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  prv_expect_calls("");

  pbl_test_assert_eq(pbl_bt_stop(), 0);
  prv_expect_calls("hs_stop gatts_reset ");

  /* Stopped already */
  pbl_test_assert_eq(pbl_bt_stop(), 0);
  prv_expect_calls("");

  /* And again */
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  prv_expect_calls("gap_init gatt_init add_services sched_start adv_sync ");
}

PBL_TEST(bt_init, failed_services) {
  s_add_services_rc = -ENOMEM;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), -EIO);
  prv_expect_calls("gap_init gatt_init add_services gatts_reset ");

  /* Stopped: it may be started again */
  s_add_services_rc = 0;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
}

PBL_TEST(bt_init, no_address_stops_the_host) {
  s_ensure_addr_rc = BLE_HS_ENOADDR;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), -EADDRNOTAVAIL);
  prv_expect_calls("gap_init gatt_init add_services sched_start adv_sync hs_stop gatts_reset ");

  s_ensure_addr_rc = 0;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
}

PBL_TEST(bt_init, random_identity_address_is_set) {
  s_id_addr_rc = 0;
  s_id_addr = (ble_addr_t){BLE_ADDR_RANDOM, {1, 2, 3, 4, 5, 0xc6}};
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  pbl_test_assert_eq(s_num_set_rnd, 1);
  pbl_test_assert_mem_eq(s_rnd, s_id_addr.val, sizeof(s_rnd));
}

PBL_TEST(bt_init, public_identity_address_is_left_to_the_controller) {
  s_id_addr_rc = 0;
  s_id_addr = (ble_addr_t){BLE_ADDR_PUBLIC, {1, 2, 3, 4, 5, 6}};
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  pbl_test_assert_eq(s_num_set_rnd, 0);
}

PBL_TEST(bt_init, identity_address_errors) {
  s_id_addr_rc = -EIO;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), -EADDRNOTAVAIL);

  s_id_addr_rc = 0;
  s_id_addr = (ble_addr_t){BLE_ADDR_RANDOM, {1, 2, 3, 4, 5, 0xc6}};
  s_set_rnd_rc = BLE_HS_EINVAL;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), -EADDRNOTAVAIL);
}

PBL_TEST(bt_init, failed_data_length_is_not_fatal) {
  s_data_len_rc = BLE_HS_ECONTROLLER;
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
}

PBL_TEST(bt_init, sync_while_stopped) {
  /* The host synchronized again on its own */
  ble_hs_cfg.sync_cb();
  prv_expect_calls("adv_sync ");

  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  prv_expect_calls("gap_init gatt_init add_services sched_start adv_sync ");
}

PBL_TEST(bt_init, refused_stop) {
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);

  /* Stopped already */
  s_stop_rc = BLE_HS_EALREADY;
  pbl_test_assert_eq(pbl_bt_stop(), 0);
  prv_expect_calls("gap_init gatt_init add_services sched_start adv_sync hs_stop gatts_reset ");

  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  s_stop_rc = BLE_HS_EUNKNOWN;
  pbl_test_assert_eq(pbl_bt_stop(), 0);
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
}

PBL_TEST(bt_init, host_reset_panics) {
  pbl_test_assert_panic(ble_hs_cfg.reset_cb(BLE_HS_ETIMEOUT));
}

PBL_TEST(bt_init, stop_timeout) {
  pbl_test_assert_eq(pbl_bt_start(s_test_irk), 0);
  prv_expect_calls("gap_init gatt_init add_services sched_start adv_sync ");

  s_stops = false;
  pbl_test_assert_eq(pbl_bt_stop(), -ETIMEDOUT);
  prv_expect_calls("hs_stop ");

  pbl_test_assert_eq(pbl_bt_start(s_test_irk), -EBUSY);
}
