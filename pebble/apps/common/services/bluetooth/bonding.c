/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/prf_store.h>
#include <pbl/drivers/rng.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <pebble/services/bluetooth/advertising.h>
#include <pebble/services/bluetooth/bluetooth_ctl.h>
#include <pebble/services/bluetooth/bonding.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/services/bluetooth/pairability.h>
#include <syscfg/syscfg.h>

PBL_LOG_MODULE_DECLARE(service_bluetooth, CONFIG_SERVICE_BLUETOOTH_LOG_LEVEL);

static int prv_get_prf_pairing(struct pbl_bt_bond_keys *keys, char *name) {
  memset(keys, 0, sizeof(*keys));

  return pbl_bt_prf_store_get_pairing(&keys->peer, &keys->our, name);
}

struct others {
  const ble_addr_t *keep;
  ble_addr_t addrs[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
  size_t count;
};

static void prv_collect_others_cb(const struct pbl_bt_bond_info *info, void *user_data) {
  struct others *others = user_data;

  if (others->count < PBL_ARRAY_SIZE(others->addrs) &&
      ble_addr_cmp(&info->addr, others->keep) != 0) {
    others->addrs[others->count++] = info->addr;
  }
}

static void prv_delete_others(const ble_addr_t *keep) {
  struct others others = {
    .keep = keep,
  };

  pbl_bt_foreach_bond(prv_collect_others_cb, &others);

  for (size_t i = 0U; i < others.count; i++) {
    (void)pbl_bt_unpair(&others.addrs[i]);
  }
}

struct first_bond {
  ble_addr_t addr;
  bool found;
};

static void prv_first_bond_cb(const struct pbl_bt_bond_info *info, void *user_data) {
  struct first_bond *first = user_data;

  if (!first->found) {
    first->addr = info->addr;
    first->found = true;
  }
}

// The stack's store shares its bond with the PRF store: that is the one kept.
void bt_bonding_init(void) {
  struct first_bond first = {};
  struct pbl_bt_bond_keys keys;
  int ret;

  ret = prv_get_prf_pairing(&keys, nullptr);
  if (ret != 0 && ret != -ENOENT) {
    // Which bond to keep is not known
    PBL_LOG_ERR("Could not read the pairing of the PRF store: %d", ret);
    return;
  }

  if (ret == 0 && pbl_bt_bond_get(&keys.peer.peer_addr, nullptr) == 0) {
    prv_delete_others(&keys.peer.peer_addr);
    return;
  }

  pbl_bt_foreach_bond(prv_first_bond_cb, &first);
  if (first.found) {
    prv_delete_others(&first.addr);
  }
}

static int prv_get_stored_root_keys(uint8_t keys[][PBL_BT_PRF_STORE_KEY_SIZE]) {
  int ret;

  for (size_t i = 0U; i < PBL_BT_PRF_STORE_ROOT_KEY_NUM; i++) {
    ret = pbl_bt_prf_store_get_root_key(i, keys[i]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

int bt_bonding_get_root_keys(uint8_t keys[][PBL_BT_PRF_STORE_KEY_SIZE]) {
  int ret;

  // Keys that could not be read are not replaced: the bond is made with them
  ret = prv_get_stored_root_keys(keys);
  if (ret != -ENOENT) {
    return ret;
  }

  for (size_t i = 0U; i < PBL_BT_PRF_STORE_ROOT_KEY_NUM; i++) {
    if (pbl_rng_read(RNG, keys[i], sizeof(keys[i])) != 0) {
      return -EIO;
    }
  }

  // They still serve until the next boot.
  if (pbl_bt_prf_store_set_root_keys(keys) != 0) {
    PBL_LOG_ERR("Could not store the root keys");
  }

  return 0;
}

bool bt_bonding_get_peer_name(const ble_addr_t *addr, char *name) {
  struct pbl_bt_bond_keys stored;

  return prv_get_prf_pairing(&stored, name) == 0 &&
         ble_addr_cmp(&stored.peer.peer_addr, addr) == 0 && name[0] != '\0';
}

void bt_bonding_set_peer_name(const ble_addr_t *addr, const char *name) {
  char stored_name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  struct pbl_bt_bond_keys stored;

  if (prv_get_prf_pairing(&stored, stored_name) != 0 ||
      ble_addr_cmp(&stored.peer.peer_addr, addr) != 0 ||
      strncmp(stored_name, name, sizeof(stored_name)) == 0) {
    return;
  }

  (void)pbl_bt_prf_store_set_pairing_name(name);
}

static void prv_bond_added(const struct pbl_bt_bond_info *info) {
  prv_delete_others(&info->addr);

  if (!bt_ctl_is_bluetooth_running()) {
    return;
  }

  bt_link_handle_bond_added();
  bt_advertising_set_reconnectable(true);
  bt_pairability_update_due_to_bonding_change();
}

static void prv_bond_deleted(const ble_addr_t *addr) {
  // The peer paired again since.
  if (pbl_bt_bond_get(addr, nullptr) == 0) {
    return;
  }

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  bt_handsfree_handle_bond_deleted(addr->val);
#endif

  if (!bt_ctl_is_bluetooth_running()) {
    return;
  }

  bt_link_handle_bond_deleted();
  bt_advertising_set_reconnectable(pbl_bt_bond_count() > 0);
  bt_pairability_update_due_to_bonding_change();
}

PBL_BT_BOND_LISTENER_DEFINE(bonding, .added = prv_bond_added, .deleted = prv_bond_deleted);
