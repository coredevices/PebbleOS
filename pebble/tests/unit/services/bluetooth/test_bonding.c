/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/prf_store.h>
#include <pbl/drivers/rng.h>
#include <pbl/util/size.h>

#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/bluetooth_ctl.h>
#include <pebble/services/bluetooth/bonding.h>
#include <pebble/services/bluetooth/gateway.h>

#define MAX_BONDS 4

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_bt_bond_listener, bt_bond);

static struct pbl_bt_bond_keys s_bonds[MAX_BONDS];
static size_t s_num_bonds;

static int prv_find(const ble_addr_t *addr) {
  for (size_t i = 0; i < s_num_bonds; i++) {
    if (ble_addr_cmp(&s_bonds[i].peer.peer_addr, addr) == 0) {
      return (int)i;
    }
  }

  return -ENOENT;
}

void pbl_bt_foreach_bond(pbl_bt_bond_cb_t func, void *user_data) {
  for (size_t i = 0; i < s_num_bonds; i++) {
    const struct pbl_bt_bond_info info = {
      .addr = s_bonds[i].peer.peer_addr,
    };

    func(&info, user_data);
  }
}

size_t pbl_bt_bond_count(void) {
  return s_num_bonds;
}

int pbl_bt_bond_get(const ble_addr_t *addr, struct pbl_bt_bond_info *info) {
  return prv_find(addr) < 0 ? -ENOENT : 0;
}

int pbl_bt_bond_get_keys(const ble_addr_t *addr, struct pbl_bt_bond_keys *keys) {
  const int idx = prv_find(addr);

  if (idx < 0) {
    return idx;
  }

  *keys = s_bonds[idx];

  return 0;
}

int pbl_bt_bond_set_keys(const struct pbl_bt_bond_keys *keys) {
  int idx = prv_find(&keys->peer.peer_addr);

  if (idx < 0) {
    pbl_test_assert(s_num_bonds < MAX_BONDS);
    idx = (int)s_num_bonds++;
  }

  s_bonds[idx] = *keys;

  return 0;
}

int pbl_bt_unpair(const ble_addr_t *addr) {
  const int idx = prv_find(addr);

  if (idx < 0) {
    return idx;
  }

  s_bonds[idx] = s_bonds[--s_num_bonds];

  return 0;
}

const struct pbl_rng *const RNG = nullptr;

int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  static uint32_t s_next = 0x1234;
  uint8_t *out = buf;

  for (size_t i = 0U; i < len; i += sizeof(s_next)) {
    uint32_t word = s_next++;

    memcpy(&out[i], &word, len - i < sizeof(word) ? len - i : sizeof(word));
  }

  return 0;
}

bool bt_ctl_is_bluetooth_running(void) {
  return false;
}

void bt_link_handle_bond_deleted(void) {
}

void bt_link_handle_bond_added(void) {
}

void bt_advertising_set_reconnectable(bool reconnectable) {
}

void bt_pairability_update_due_to_bonding_change(void) {
}

static struct pbl_bt_bond_keys prv_keys(uint8_t id) {
  struct pbl_bt_bond_keys keys = {
    .peer =
        {
          .peer_addr.val = {id, 2, 3, 4, 5, 6},
          .key_size = 16,
          .ediv = id,
          .rand_num = 0x1000U + id,
          .ltk_present = 1,
          .irk_present = 1,
          .sc = 1,
        },
    .our = {
      .peer_addr.val = {id, 2, 3, 4, 5, 6},
      .key_size = 16,
      .ediv = (uint16_t)(id + 1U),
      .rand_num = 0x2000U + id,
      .ltk_present = 1,
      .sc = 1,
    },
  };

  memset(keys.peer.ltk, id, sizeof(keys.peer.ltk));
  memset(keys.our.ltk, id + 1, sizeof(keys.our.ltk));
  memset(keys.peer.irk, id + 2, sizeof(keys.peer.irk));

  return keys;
}

/* What the stack does: its store shares the bond with the PRF store, and tells the listeners. */
static void prv_add(const struct pbl_bt_bond_keys *keys) {
  const struct pbl_bt_bond_info info = {
    .addr = keys->peer.peer_addr,
  };

  pbl_bt_bond_set_keys(keys);
  pbl_bt_prf_store_set_pairing(&keys->peer, &keys->our, nullptr);
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_bt_bond_listener, bt_bond, listener) {
    listener->added(&info);
  }
}

PBL_TEST_SETUP(bonding) {
  fake_spi_flash_init(0, 0x1000000);
  pbl_bt_prf_store_init();
  s_num_bonds = 0;
}

PBL_TEST(bonding, init_without_bonds) {
  bt_bonding_init();

  pbl_test_assert_eq(s_num_bonds, 0);
}

PBL_TEST(bonding, init_keeps_the_bond_of_the_prf_store) {
  const struct pbl_bt_bond_keys other = prv_keys(1);
  const struct pbl_bt_bond_keys prf = prv_keys(2);

  pbl_bt_bond_set_keys(&other);
  pbl_bt_bond_set_keys(&prf);
  pbl_bt_prf_store_set_pairing(&prf.peer, &prf.our, "Phone");

  bt_bonding_init();

  pbl_test_assert_eq(s_num_bonds, 1);
  pbl_test_assert_eq(pbl_bt_bond_get(&prf.peer.peer_addr, nullptr), 0);
}

PBL_TEST(bonding, init_keeps_one_bond) {
  const struct pbl_bt_bond_keys first = prv_keys(1);
  const struct pbl_bt_bond_keys second = prv_keys(2);

  pbl_bt_bond_set_keys(&first);
  pbl_bt_bond_set_keys(&second);

  bt_bonding_init();

  pbl_test_assert_eq(s_num_bonds, 1);
  pbl_test_assert_eq(pbl_bt_bond_get(&first.peer.peer_addr, nullptr), 0);
}

PBL_TEST(bonding, new_bond_replaces_the_others) {
  const struct pbl_bt_bond_keys first = prv_keys(1);
  const struct pbl_bt_bond_keys second = prv_keys(2);
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  prv_add(&first);

  bt_bonding_set_peer_name(&first.peer.peer_addr, "First");
  pbl_test_assert(bt_bonding_get_peer_name(&first.peer.peer_addr, name));
  pbl_test_assert_str_eq(name, "First");

  prv_add(&second);

  pbl_test_assert_eq(s_num_bonds, 1);
  pbl_test_assert_eq(pbl_bt_bond_get(&second.peer.peer_addr, nullptr), 0);
  pbl_test_assert(!bt_bonding_get_peer_name(&second.peer.peer_addr, name));
  pbl_test_assert(!bt_bonding_get_peer_name(&first.peer.peer_addr, name));
}

PBL_TEST(bonding, root_keys_are_generated_once) {
  uint8_t keys[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE];
  uint8_t again[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE];
  const uint8_t none[PBL_BT_PRF_STORE_KEY_SIZE] = {};

  bt_bonding_get_root_keys(keys);
  pbl_test_assert(memcmp(&keys[PBL_BT_PRF_STORE_ROOT_KEY_IR], &none, sizeof(none)) != 0);

  bt_bonding_get_root_keys(again);
  pbl_test_assert_mem_eq(keys, again, sizeof(keys));
}

PBL_TEST(bonding, root_keys_that_cannot_be_read_are_not_replaced) {
  uint8_t keys[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE];
  uint8_t again[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE];

  pbl_test_assert_eq(bt_bonding_get_root_keys(keys), 0);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_READ, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(bt_bonding_get_root_keys(again), -EIO);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  pbl_test_assert_eq(bt_bonding_get_root_keys(again), 0);
  pbl_test_assert_mem_eq(keys, again, sizeof(keys));
}

PBL_TEST(bonding, init_keeps_the_bonds_when_the_prf_store_cannot_be_read) {
  const struct pbl_bt_bond_keys other = prv_keys(1);
  const struct pbl_bt_bond_keys prf = prv_keys(2);

  pbl_bt_bond_set_keys(&other);
  pbl_bt_bond_set_keys(&prf);
  pbl_bt_prf_store_set_pairing(&prf.peer, &prf.our, "Phone");

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_READ, 0U, UINT32_MAX, -EIO);
  bt_bonding_init();
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);
  pbl_test_assert_eq(s_num_bonds, 2);

  bt_bonding_init();
  pbl_test_assert_eq(s_num_bonds, 1);
  pbl_test_assert_eq(pbl_bt_bond_get(&prf.peer.peer_addr, nullptr), 0);
}
