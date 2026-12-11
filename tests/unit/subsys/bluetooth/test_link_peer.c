/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/link/peer.h"

#include <errno.h>
#include <string.h>

#include <pbl/settings/settings.h>

#include <host/ble_hs.h>
#include <host/ble_store.h>
#include <pbl_test.h>

/* The settings file of the last peer: one record, which outlives a restart */

static char s_key[8];
static size_t s_key_len;
static uint8_t s_val[PEER_ADDR_LEN];
static size_t s_val_len;
static bool s_open;
static int s_open_ret;
static int s_writes;

int pbl_settings_open(struct pbl_settings_file *file, const char *name, int max_used_space) {
  pbl_test_assert(!s_open);
  pbl_test_assert_str_eq(name, CONFIG_BT_LINK_FILE);
  if (s_open_ret != 0) {
    return s_open_ret;
  }
  s_open = true;

  return 0;
}

void pbl_settings_close(struct pbl_settings_file *file) {
  pbl_test_assert(s_open);
  s_open = false;
}

static bool prv_is(const void *key, size_t key_len) {
  pbl_test_assert(s_open);
  return s_val_len != 0U && key_len == s_key_len && memcmp(key, s_key, key_len) == 0;
}

size_t pbl_settings_get_len(struct pbl_settings_file *file, const void *key, size_t key_len) {
  return prv_is(key, key_len) ? s_val_len : 0U;
}

int pbl_settings_get(struct pbl_settings_file *file, const void *key, size_t key_len, void *val_out,
                     size_t val_out_len) {
  if (!prv_is(key, key_len)) {
    return -ENOENT;
  }
  pbl_test_assert(val_out_len <= s_val_len);
  memcpy(val_out, s_val, val_out_len);

  return 0;
}

int pbl_settings_set(struct pbl_settings_file *file, const void *key, size_t key_len,
                     const void *val, size_t val_len) {
  pbl_test_assert(s_open);
  pbl_test_assert(key_len <= sizeof(s_key));
  pbl_test_assert_eq(val_len, sizeof(s_val));
  memcpy(s_key, key, key_len);
  s_key_len = key_len;
  memcpy(s_val, val, val_len);
  s_val_len = val_len;
  s_writes++;

  return 0;
}

int pbl_settings_delete(struct pbl_settings_file *file, const void *key, size_t key_len) {
  if (!prv_is(key, key_len)) {
    return -ENOENT;
  }
  s_val_len = 0U;
  s_writes++;

  return 0;
}

/* The key store: the peers it has a link key of, in its order */

static const uint8_t s_first[PEER_ADDR_LEN] = {1, 1, 1, 1, 1, 1};
static const uint8_t s_second[PEER_ADDR_LEN] = {2, 2, 2, 2, 2, 2};
static const uint8_t s_third[PEER_ADDR_LEN] = {3, 3, 3, 3, 3, 3};

static const uint8_t *s_bonded[4];
static size_t s_num_bonded;

int ble_store_iterate(int obj_type, ble_store_iterator_fn *callback, void *cookie) {
  pbl_test_assert_eq(obj_type, BLE_STORE_OBJ_TYPE_BR_LINK_KEY);
  for (size_t i = 0U; i < s_num_bonded; i++) {
    union ble_store_value value = {0};

    memcpy(value.br_link_key.peer_addr.val, s_bonded[i], PEER_ADDR_LEN);
    if (callback(obj_type, &value, cookie) != 0) {
      break;
    }
  }

  return 0;
}

static void prv_bond(const uint8_t *addr) {
  s_bonded[s_num_bonded++] = addr;
}

static void prv_expect(const uint8_t *expected) {
  uint8_t addr[PEER_ADDR_LEN];

  memset(addr, 0xff, sizeof(addr));
  pbl_test_assert(pbl_bt_link__peer_choose(addr));
  pbl_test_assert_mem_eq(addr, expected, sizeof(addr));
}

PBL_TEST_SETUP(link_peer) {
  s_val_len = 0U;
  s_open = false;
  s_open_ret = 0;
  s_writes = 0;
  s_num_bonded = 0U;
}

PBL_TEST_TEARDOWN(link_peer) {
  pbl_test_assert(!s_open);
}

PBL_TEST(link_peer, none_without_a_link_key) {
  uint8_t addr[PEER_ADDR_LEN];

  pbl_test_assert(!pbl_bt_link__peer_choose(addr));

  /* Also if there was a last peer */
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);
  pbl_test_assert(!pbl_bt_link__peer_choose(addr));
}

PBL_TEST(link_peer, first_link_key_without_a_last_peer) {
  prv_bond(s_first);
  prv_bond(s_second);
  prv_expect(s_first);
}

PBL_TEST(link_peer, last_peer_first) {
  prv_bond(s_first);
  prv_bond(s_second);
  prv_bond(s_third);

  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);
  prv_expect(s_second);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_third), 0);
  prv_expect(s_third);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_first), 0);
  prv_expect(s_first);
}

PBL_TEST(link_peer, outlives_a_restart) {
  prv_bond(s_first);
  prv_bond(s_second);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);

  /* Nothing is kept but the file */
  pbl_test_assert_eq(s_val_len, PEER_ADDR_LEN);
  pbl_test_assert_mem_eq(s_val, s_second, PEER_ADDR_LEN);
  prv_expect(s_second);
}

PBL_TEST(link_peer, written_only_when_it_changes) {
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);
  pbl_test_assert_eq(s_writes, 1);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_first), 0);
  pbl_test_assert_eq(s_writes, 2);
}

PBL_TEST(link_peer, a_last_peer_whose_key_is_gone_is_not_gone_back_to) {
  prv_bond(s_first);
  prv_bond(s_third);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);
  prv_expect(s_first);
}

PBL_TEST(link_peer, without_the_file) {
  prv_bond(s_first);
  prv_bond(s_second);
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_second), 0);

  s_open_ret = -EIO;
  pbl_test_assert_eq(pbl_bt_link__peer_set_last(s_third), -EIO);
  prv_expect(s_first);
}
