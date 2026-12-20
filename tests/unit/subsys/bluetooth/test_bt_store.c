/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/store.h"

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/bond.h>

#include <host/ble_hs.h>
#include <host/ble_store.h>
#include <pbl_test.h>
#include <store/config/ble_store_config.h>

#define MAX_BONDS MYNEWT_VAL(BLE_STORE_MAX_BONDS)

struct ble_hs_cfg ble_hs_cfg;

/* NimBLE's store: the records of each kind, in the order they were written */

static struct ble_store_value_sec s_our[MAX_BONDS];
static size_t s_num_our;
static struct ble_store_value_sec s_peer[MAX_BONDS];
static size_t s_num_peer;
static int s_num_writes;
static int s_num_other_writes;
static int s_write_rc;
static int s_delete_rc;
static bool s_config_init;

/* The peer of a connection the device made, as a central, if any */
static const ble_addr_t *s_central_peer;

int ble_gap_conn_find_by_addr(const ble_addr_t *addr, struct ble_gap_conn_desc *out_desc) {
  if (s_central_peer == nullptr || ble_addr_cmp(addr, s_central_peer) != 0) {
    return BLE_HS_ENOTCONN;
  }
  *out_desc = (struct ble_gap_conn_desc){.peer_id_addr = *addr, .role = BLE_GAP_ROLE_MASTER};
  return 0;
}

static void prv_sec_table(int obj_type, struct ble_store_value_sec **table, size_t **num) {
  pbl_test_assert(obj_type == BLE_STORE_OBJ_TYPE_OUR_SEC ||
                  obj_type == BLE_STORE_OBJ_TYPE_PEER_SEC);
  *table = (obj_type == BLE_STORE_OBJ_TYPE_OUR_SEC) ? s_our : s_peer;
  *num = (obj_type == BLE_STORE_OBJ_TYPE_OUR_SEC) ? &s_num_our : &s_num_peer;
}

/* As NimBLE looks a record up: the idx-th match, of any peer if the key names none */
static int prv_find(int obj_type, const struct ble_store_key_sec *key) {
  struct ble_store_value_sec *table;
  size_t *num;
  uint8_t skipped = 0U;

  prv_sec_table(obj_type, &table, &num);
  for (size_t i = 0U; i < *num; i++) {
    if (ble_addr_cmp(&key->peer_addr, BLE_ADDR_ANY) != 0 &&
        ble_addr_cmp(&key->peer_addr, &table[i].peer_addr) != 0) {
      continue;
    }
    if (skipped++ == key->idx) {
      return (int)i;
    }
  }

  return -1;
}

void ble_store_config_init(void) {
  s_config_init = true;
}

int ble_store_config_read(int obj_type, const union ble_store_key *key,
                          union ble_store_value *value) {
  struct ble_store_value_sec *table;
  size_t *num;
  int i;

  if (obj_type != BLE_STORE_OBJ_TYPE_OUR_SEC && obj_type != BLE_STORE_OBJ_TYPE_PEER_SEC) {
    return BLE_HS_ENOENT;
  }

  prv_sec_table(obj_type, &table, &num);
  i = prv_find(obj_type, &key->sec);
  if (i < 0) {
    return BLE_HS_ENOENT;
  }
  value->sec = table[i];

  return 0;
}

int ble_store_config_write(int obj_type, const union ble_store_value *value) {
  struct ble_store_value_sec *table;
  size_t *num;
  union ble_store_key key;
  int i;

  if (s_write_rc != 0) {
    return s_write_rc;
  }

  if (obj_type != BLE_STORE_OBJ_TYPE_OUR_SEC && obj_type != BLE_STORE_OBJ_TYPE_PEER_SEC) {
    s_num_other_writes++;
    return 0;
  }

  prv_sec_table(obj_type, &table, &num);
  ble_store_key_from_value_sec(&key.sec, &value->sec);
  i = prv_find(obj_type, &key.sec);
  if (i < 0) {
    pbl_test_assert(*num < MAX_BONDS);
    i = (int)(*num)++;
  }
  table[i] = value->sec;
  s_num_writes++;

  return 0;
}

int ble_store_config_delete(int obj_type, const union ble_store_key *key) {
  struct ble_store_value_sec *table;
  size_t *num;
  int i;

  if (s_delete_rc != 0) {
    return s_delete_rc;
  }

  prv_sec_table(obj_type, &table, &num);
  i = prv_find(obj_type, &key->sec);
  if (i < 0) {
    return BLE_HS_ENOENT;
  }
  memmove(&table[i], &table[i + 1], (*num - (size_t)i - 1U) * sizeof(table[0]));
  (*num)--;

  return 0;
}

void ble_store_key_from_value_sec(struct ble_store_key_sec *out_key,
                                  const struct ble_store_value_sec *value) {
  out_key->peer_addr = value->peer_addr;
  out_key->idx = 0;
}

/* As NimBLE does it, through the callbacks the store installed */
int ble_store_util_delete_peer(const ble_addr_t *peer_id_addr) {
  static const int types[] = {BLE_STORE_OBJ_TYPE_OUR_SEC, BLE_STORE_OBJ_TYPE_PEER_SEC};
  union ble_store_key key = {.sec = {.peer_addr = *peer_id_addr}};

  for (size_t i = 0U; i < sizeof(types) / sizeof(types[0]); i++) {
    int rc = ble_hs_cfg.store_delete_cb(types[i], &key);

    if (rc != 0 && rc != BLE_HS_ENOENT) {
      return rc;
    }
  }

  return 0;
}

int ble_store_util_status_rr(struct ble_store_status_event *event, void *arg) {
  return 0;
}

/* What the bond listener heard */

static int s_num_added;
static int s_num_changed;
static int s_num_deleted;
static struct pbl_bt_bond_info s_last_info;
static ble_addr_t s_last_deleted;

static void prv_added(const struct pbl_bt_bond_info *info) {
  s_num_added++;
  s_last_info = *info;
}

static void prv_changed(const struct pbl_bt_bond_info *info) {
  s_num_changed++;
  s_last_info = *info;
}

static void prv_deleted(const ble_addr_t *addr) {
  s_num_deleted++;
  s_last_deleted = *addr;
}

PBL_BT_BOND_LISTENER_DEFINE(test, .added = prv_added, .changed = prv_changed,
                            .deleted = prv_deleted);

/* A listener that only hears of deletions */
PBL_BT_BOND_LISTENER_DEFINE(test_none);

static const ble_addr_t s_a = {BLE_ADDR_PUBLIC, {1, 1, 1, 1, 1, 1}};
static const ble_addr_t s_b = {BLE_ADDR_RANDOM, {2, 2, 2, 2, 2, 0xc2}};
static const ble_addr_t s_c = {BLE_ADDR_PUBLIC, {3, 3, 3, 3, 3, 3}};

static struct ble_store_value_sec prv_sec(const ble_addr_t *addr, uint8_t seed) {
  struct ble_store_value_sec sec = {
    .peer_addr = *addr,
    .key_size = 16,
    .ediv = seed,
    .rand_num = seed,
    .ltk_present = 1,
    .irk_present = 1,
    .authenticated = 1,
    .sc = 1,
  };

  memset(sec.ltk, seed, sizeof(sec.ltk));
  memset(sec.irk, seed + 1, sizeof(sec.irk));

  return sec;
}

static int prv_stack_write(int obj_type, const struct ble_store_value_sec *sec) {
  union ble_store_value value = {.sec = *sec};

  return ble_hs_cfg.store_write_cb(obj_type, &value);
}

/* Bonds as pairing does: our keys first, then the peer's */
static void prv_pair(const ble_addr_t *addr, uint8_t seed) {
  struct ble_store_value_sec sec = prv_sec(addr, seed);

  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_OUR_SEC, &sec), 0);
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), 0);
}

PBL_TEST_SETUP(bt_store) {
  memset(&ble_hs_cfg, 0, sizeof(ble_hs_cfg));
  s_num_our = 0U;
  s_num_peer = 0U;
  s_num_writes = 0;
  s_num_other_writes = 0;
  s_write_rc = 0;
  s_delete_rc = 0;
  s_config_init = false;
  s_central_peer = nullptr;
  s_num_added = 0;
  s_num_changed = 0;
  s_num_deleted = 0;
  memset(&s_last_info, 0, sizeof(s_last_info));

  pbl_bt__store_set_local_irk((const uint8_t[16]){0});
  pbl_bt__store_init();
}

PBL_TEST(bt_store, init_installs_the_callbacks) {
  pbl_test_assert(s_config_init);
  pbl_test_assert(ble_hs_cfg.store_read_cb != nullptr);
  pbl_test_assert(ble_hs_cfg.store_write_cb != nullptr);
  pbl_test_assert(ble_hs_cfg.store_delete_cb != nullptr);
  pbl_test_assert(ble_hs_cfg.store_gen_key_cb != nullptr);
  pbl_test_assert(ble_hs_cfg.store_status_cb == ble_store_util_status_rr);
}

PBL_TEST(bt_store, gen_key_gives_the_local_irk) {
  static const uint8_t irk[16] = {0xa5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  struct ble_store_gen_key gen_key = {};

  /* None set yet */
  pbl_test_assert_eq(ble_hs_cfg.store_gen_key_cb(BLE_STORE_GEN_KEY_IRK, &gen_key, 0),
                     BLE_HS_ENOTSUP);

  pbl_bt__store_set_local_irk(irk);
  pbl_test_assert_eq(ble_hs_cfg.store_gen_key_cb(BLE_STORE_GEN_KEY_IRK, &gen_key, 0), 0);
  pbl_test_assert_mem_eq(gen_key.irk, irk, sizeof(irk));

  /* Other keys are NimBLE's to make */
  pbl_test_assert_eq(ble_hs_cfg.store_gen_key_cb(BLE_STORE_GEN_KEY_LTK, &gen_key, 0),
                     BLE_HS_ENOTSUP);
}

PBL_TEST(bt_store, pairing_adds_a_bond) {
  struct pbl_bt_bond_info info;

  pbl_test_assert_eq(pbl_bt_bond_count(), 0);
  pbl_test_assert_eq(pbl_bt_bond_get(&s_a, &info), -ENOENT);

  /* Our keys alone are no bond */
  struct ble_store_value_sec sec = prv_sec(&s_a, 7);
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_OUR_SEC, &sec), 0);
  pbl_test_assert_eq(s_num_added, 0);
  pbl_test_assert_eq(s_num_changed, 0);

  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), 0);
  pbl_test_assert_eq(s_num_added, 1);
  pbl_test_assert_eq(s_num_changed, 0);
  pbl_test_assert_eq(ble_addr_cmp(&s_last_info.addr, &s_a), 0);
  pbl_test_assert(s_last_info.irk_valid);
  pbl_test_assert_mem_eq(s_last_info.irk, sec.irk, sizeof(sec.irk));

  pbl_test_assert_eq(pbl_bt_bond_count(), 1);
  pbl_test_assert_eq(pbl_bt_bond_get(&s_a, &info), 0);
  pbl_test_assert_eq(ble_addr_cmp(&info.addr, &s_a), 0);
  pbl_test_assert_eq(pbl_bt_bond_get(&s_a, nullptr), 0);
  pbl_test_assert_eq(pbl_bt_bond_get(&s_b, nullptr), -ENOENT);
}

PBL_TEST(bt_store, pairing_again_changes_the_bond) {
  struct ble_store_value_sec sec = prv_sec(&s_a, 9);

  prv_pair(&s_a, 7);
  pbl_test_assert_eq(s_num_added, 1);

  /* Our keys of a known peer report its bond */
  sec.irk_present = 0;
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_OUR_SEC, &sec), 0);
  pbl_test_assert_eq(s_num_changed, 1);
  pbl_test_assert(s_last_info.irk_valid);

  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), 0);
  pbl_test_assert_eq(s_num_added, 1);
  pbl_test_assert_eq(s_num_changed, 2);
  pbl_test_assert(!s_last_info.irk_valid);
  pbl_test_assert_eq(pbl_bt_bond_count(), 1);
}

PBL_TEST(bt_store, unsupported_keys_are_dropped) {
  struct ble_store_value_sec sec = prv_sec(&s_a, 1);

  sec.key_size = 7;
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), BLE_HS_ENOTSUP);

  sec = prv_sec(&s_a, 1);
  sec.csrk_present = 1;
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_OUR_SEC, &sec), BLE_HS_ENOTSUP);

  pbl_test_assert_eq(s_num_writes, 0);
  pbl_test_assert_eq(s_num_added, 0);
}

PBL_TEST(bt_store, accessory_does_not_bond) {
  struct ble_store_value_sec sec = prv_sec(&s_a, 1);

  s_central_peer = &s_a;
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_OUR_SEC, &sec), BLE_HS_EREJECT);
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), BLE_HS_EREJECT);
  pbl_test_assert_eq(s_num_writes, 0);
  pbl_test_assert_eq(s_num_added, 0);

  /* Another peer still bonds meanwhile */
  prv_pair(&s_b, 2);
  pbl_test_assert_eq(s_num_added, 1);
}

PBL_TEST(bt_store, failed_write_reports_nothing) {
  struct ble_store_value_sec sec = prv_sec(&s_a, 1);

  s_write_rc = BLE_HS_ESTORE_CAP;
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), BLE_HS_ESTORE_CAP);
  pbl_test_assert_eq(s_num_added, 0);
  pbl_test_assert_eq(pbl_bt_bond_count(), 0);
}

PBL_TEST(bt_store, other_records_pass_through) {
  union ble_store_value value = {.cccd = {.peer_addr = s_a, .chr_val_handle = 3, .flags = 1}};
  union ble_store_key key = {.cccd = {.peer_addr = s_a}};

  pbl_test_assert_eq(ble_hs_cfg.store_write_cb(BLE_STORE_OBJ_TYPE_CCCD, &value), 0);
  pbl_test_assert_eq(s_num_other_writes, 1);
  pbl_test_assert_eq(s_num_added, 0);

  pbl_test_assert_eq(ble_hs_cfg.store_read_cb(BLE_STORE_OBJ_TYPE_CCCD, &key, &value),
                     BLE_HS_ENOENT);
}

struct seen {
  ble_addr_t addrs[MAX_BONDS];
  int count;
};

static void prv_seen(const struct pbl_bt_bond_info *info, void *user_data) {
  struct seen *seen = user_data;

  seen->addrs[seen->count++] = info->addr;
}

PBL_TEST(bt_store, foreach_lists_every_bond) {
  struct seen seen = {};

  pbl_bt_foreach_bond(prv_seen, &seen);
  pbl_test_assert_eq(seen.count, 0);

  prv_pair(&s_a, 1);
  prv_pair(&s_b, 2);
  pbl_test_assert_eq(pbl_bt_bond_count(), 2);

  pbl_bt_foreach_bond(prv_seen, &seen);
  pbl_test_assert_eq(seen.count, 2);
  pbl_test_assert_eq(ble_addr_cmp(&seen.addrs[0], &s_a), 0);
  pbl_test_assert_eq(ble_addr_cmp(&seen.addrs[1], &s_b), 0);
}

PBL_TEST(bt_store, get_keys) {
  struct pbl_bt_bond_keys keys;
  struct ble_store_value_sec sec = prv_sec(&s_b, 4);

  pbl_test_assert_eq(pbl_bt_bond_get_keys(&s_b, &keys), -ENOENT);

  /* The peer's keys without ours */
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &sec), 0);
  pbl_test_assert_eq(pbl_bt_bond_get_keys(&s_b, &keys), 0);
  pbl_test_assert_mem_eq(keys.peer.ltk, sec.ltk, sizeof(sec.ltk));
  pbl_test_assert(!keys.our.ltk_present);

  sec = prv_sec(&s_b, 5);
  pbl_test_assert_eq(prv_stack_write(BLE_STORE_OBJ_TYPE_OUR_SEC, &sec), 0);
  pbl_test_assert_eq(pbl_bt_bond_get_keys(&s_b, &keys), 0);
  pbl_test_assert(keys.our.ltk_present);
  pbl_test_assert_mem_eq(keys.our.ltk, sec.ltk, sizeof(sec.ltk));
}

PBL_TEST(bt_store, set_keys_writes_what_changed) {
  struct pbl_bt_bond_keys keys = {.peer = prv_sec(&s_a, 1), .our = prv_sec(&s_a, 2)};
  struct pbl_bt_bond_keys read;

  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), 0);
  pbl_test_assert_eq(s_num_writes, 2);
  pbl_test_assert_eq(pbl_bt_bond_get_keys(&s_a, &read), 0);
  pbl_test_assert_mem_eq(read.peer.ltk, keys.peer.ltk, sizeof(keys.peer.ltk));
  pbl_test_assert_mem_eq(read.our.ltk, keys.our.ltk, sizeof(keys.our.ltk));
  /* Restored, not paired: no listener hears of it */
  pbl_test_assert_eq(s_num_added, 0);

  /* The same keys are not written again */
  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), 0);
  pbl_test_assert_eq(s_num_writes, 2);

  keys.peer.ediv++;
  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), 0);
  pbl_test_assert_eq(s_num_writes, 3);

  /* Without our LTK, only the peer's keys */
  keys = (struct pbl_bt_bond_keys){.peer = prv_sec(&s_c, 3)};
  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), 0);
  pbl_test_assert_eq(s_num_writes, 4);
  pbl_test_assert_eq(s_num_our, 1);
}

PBL_TEST(bt_store, set_keys_fails_when_the_store_does) {
  struct pbl_bt_bond_keys keys = {.peer = prv_sec(&s_a, 1), .our = prv_sec(&s_a, 2)};

  s_write_rc = BLE_HS_ESTORE_CAP;
  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), -EIO);

  /* The peer's keys are there, ours fail */
  s_write_rc = 0;
  keys.our.ltk_present = 0;
  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), 0);
  keys.our.ltk_present = 1;
  s_write_rc = BLE_HS_ESTORE_CAP;
  pbl_test_assert_eq(pbl_bt_bond_set_keys(&keys), -EIO);
}

PBL_TEST(bt_store, unpair_one) {
  prv_pair(&s_a, 1);
  prv_pair(&s_b, 2);

  pbl_test_assert_eq(pbl_bt_unpair(&s_c), -ENOENT);
  pbl_test_assert_eq(s_num_deleted, 0);

  pbl_test_assert_eq(pbl_bt_unpair(&s_b), 0);
  pbl_test_assert_eq(s_num_deleted, 1);
  pbl_test_assert_eq(ble_addr_cmp(&s_last_deleted, &s_b), 0);
  pbl_test_assert_eq(pbl_bt_bond_count(), 1);
  pbl_test_assert_eq(s_num_our, 1);
  pbl_test_assert_eq(pbl_bt_bond_get(&s_a, nullptr), 0);
}

PBL_TEST(bt_store, unpair_all) {
  prv_pair(&s_a, 1);
  prv_pair(&s_b, 2);
  prv_pair(&s_c, 3);

  pbl_test_assert_eq(pbl_bt_unpair(nullptr), 0);
  pbl_test_assert_eq(s_num_deleted, 3);
  pbl_test_assert_eq(pbl_bt_bond_count(), 0);
  pbl_test_assert_eq(s_num_our, 0);

  /* Nothing left to unpair */
  pbl_test_assert_eq(pbl_bt_unpair(nullptr), 0);
}

PBL_TEST(bt_store, unpair_fails_when_the_store_does) {
  prv_pair(&s_a, 1);
  prv_pair(&s_b, 2);

  s_delete_rc = BLE_HS_EUNKNOWN;
  pbl_test_assert_eq(pbl_bt_unpair(&s_a), -EIO);
  pbl_test_assert_eq(pbl_bt_unpair(nullptr), -EIO);
  pbl_test_assert_eq(s_num_deleted, 0);
  pbl_test_assert_eq(pbl_bt_bond_count(), 2);
}

PBL_TEST(bt_store, deleting_an_unknown_peer) {
  union ble_store_key key = {.sec = {.peer_addr = s_a}};

  pbl_test_assert_eq(ble_hs_cfg.store_delete_cb(BLE_STORE_OBJ_TYPE_PEER_SEC, &key), BLE_HS_ENOENT);
  pbl_test_assert_eq(s_num_deleted, 0);
}
