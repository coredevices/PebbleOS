/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "peer.h"

#include <string.h>

#include <pbl/settings/settings.h>

#include <host/ble_hs.h>
#include <host/ble_store.h>

#define FILE_NAME CONFIG_BT_LINK_FILE
#define FILE_SIZE 256

static_assert(PEER_ADDR_LEN == BLE_DEV_ADDR_LEN, "address length");

static const char s_key_last[] = "last";

struct choice {
  uint8_t last[PEER_ADDR_LEN];
  uint8_t first[PEER_ADDR_LEN];
  bool has_last;
  bool has_first;
  bool last_bonded;
};

/* Reads the last peer. Returns whether there is one. */
static bool prv_load(uint8_t *addr) {
  struct pbl_settings_file file;
  bool found;

  if (pbl_settings_open(&file, FILE_NAME, FILE_SIZE) != 0) {
    return false;
  }

  found = pbl_settings_get_len(&file, s_key_last, strlen(s_key_last)) == PEER_ADDR_LEN &&
          pbl_settings_get(&file, s_key_last, strlen(s_key_last), addr, PEER_ADDR_LEN) == 0;
  pbl_settings_close(&file);

  return found;
}

int pbl_bt_link__peer_set_last(const uint8_t *addr) {
  struct pbl_settings_file file;
  uint8_t last[PEER_ADDR_LEN];
  int ret;

  if (prv_load(last) && memcmp(last, addr, sizeof(last)) == 0) {
    return 0;
  }

  ret = pbl_settings_open(&file, FILE_NAME, FILE_SIZE);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_settings_set(&file, s_key_last, strlen(s_key_last), addr, PEER_ADDR_LEN);
  pbl_settings_close(&file);

  return ret;
}

static int prv_link_key(int obj_type, union ble_store_value *value, void *cookie) {
  struct choice *choice = cookie;
  const uint8_t *addr = value->br_link_key.peer_addr.val;

  if (!choice->has_first) {
    memcpy(choice->first, addr, sizeof(choice->first));
    choice->has_first = true;
  }
  if (choice->has_last && memcmp(choice->last, addr, sizeof(choice->last)) == 0) {
    choice->last_bonded = true;
  }

  /* All of them, until the last peer is found */
  return choice->last_bonded ? 1 : 0;
}

bool pbl_bt_link__peer_choose(uint8_t *addr) {
  struct choice choice = {0};

  choice.has_last = prv_load(choice.last);
  (void)ble_store_iterate(BLE_STORE_OBJ_TYPE_BR_LINK_KEY, prv_link_key, &choice);
  if (!choice.has_first) {
    return false;
  }

  /* A peer whose key is gone would have to pair again */
  memcpy(addr, choice.last_bonded ? choice.last : choice.first, PEER_ADDR_LEN);

  return true;
}
