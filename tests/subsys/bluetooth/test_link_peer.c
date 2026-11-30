/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/link/peer.h"

#include <errno.h>
#include <string.h>

#include <pbl/settings/settings.h>

#include <clar.h>
#include <host/ble_hs.h>
#include <host/ble_store.h>

/* The settings file of the last peer: one record, which outlives a restart */

static char s_key[8];
static size_t s_key_len;
static uint8_t s_val[PEER_ADDR_LEN];
static size_t s_val_len;
static bool s_open;
static int s_open_ret;
static int s_writes;

int pbl_settings_open(struct pbl_settings_file *file, const char *name, int max_used_space) {
  cl_assert(!s_open);
  cl_assert_equal_s(name, CONFIG_BT_LINK_FILE);
  if (s_open_ret != 0) {
    return s_open_ret;
  }
  s_open = true;

  return 0;
}

void pbl_settings_close(struct pbl_settings_file *file) {
  cl_assert(s_open);
  s_open = false;
}

static bool prv_is(const void *key, size_t key_len) {
  cl_assert(s_open);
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
  cl_assert(val_out_len <= s_val_len);
  memcpy(val_out, s_val, val_out_len);

  return 0;
}

int pbl_settings_set(struct pbl_settings_file *file, const void *key, size_t key_len,
                     const void *val, size_t val_len) {
  cl_assert(s_open);
  cl_assert(key_len <= sizeof(s_key));
  cl_assert_equal_i(val_len, sizeof(s_val));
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
  cl_assert_equal_i(obj_type, BLE_STORE_OBJ_TYPE_BR_LINK_KEY);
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
  cl_assert(pbl_bt_link__peer_choose(addr));
  cl_assert_equal_m(addr, expected, sizeof(addr));
}

void test_link_peer__initialize(void) {
  s_val_len = 0U;
  s_open = false;
  s_open_ret = 0;
  s_writes = 0;
  s_num_bonded = 0U;
}

void test_link_peer__cleanup(void) {
  cl_assert(!s_open);
}

void test_link_peer__none_without_a_link_key(void) {
  uint8_t addr[PEER_ADDR_LEN];

  cl_assert(!pbl_bt_link__peer_choose(addr));

  /* Also if there was a last peer */
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);
  cl_assert(!pbl_bt_link__peer_choose(addr));
}

void test_link_peer__first_link_key_without_a_last_peer(void) {
  prv_bond(s_first);
  prv_bond(s_second);
  prv_expect(s_first);
}

void test_link_peer__last_peer_first(void) {
  prv_bond(s_first);
  prv_bond(s_second);
  prv_bond(s_third);

  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);
  prv_expect(s_second);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_third), 0);
  prv_expect(s_third);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_first), 0);
  prv_expect(s_first);
}

void test_link_peer__outlives_a_restart(void) {
  prv_bond(s_first);
  prv_bond(s_second);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);

  /* Nothing is kept but the file */
  cl_assert_equal_i(s_val_len, PEER_ADDR_LEN);
  cl_assert_equal_m(s_val, s_second, PEER_ADDR_LEN);
  prv_expect(s_second);
}

void test_link_peer__written_only_when_it_changes(void) {
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);
  cl_assert_equal_i(s_writes, 1);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_first), 0);
  cl_assert_equal_i(s_writes, 2);
}

void test_link_peer__a_last_peer_whose_key_is_gone_is_not_gone_back_to(void) {
  prv_bond(s_first);
  prv_bond(s_third);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);
  prv_expect(s_first);
}

void test_link_peer__without_the_file(void) {
  prv_bond(s_first);
  prv_bond(s_second);
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_second), 0);

  s_open_ret = -EIO;
  cl_assert_equal_i(pbl_bt_link__peer_set_last(s_third), -EIO);
  prv_expect(s_first);
}
