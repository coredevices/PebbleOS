/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "prf_sync.h"

#include <pbl/bluetooth/prf_store.h>

/* One bonding is kept, in the PRF store. The others, and the CCCDs, stay in RAM. */

int ble_store_config_persist_our_secs(void) {
  return nimble_store__prf_sync_save();
}

int ble_store_config_persist_peer_secs(void) {
  return nimble_store__prf_sync_save();
}

int ble_store_config_persist_cccds(void) {
  return 0;
}

#ifdef CONFIG_NIMBLE_BLE_BREDR
int ble_store_config_persist_br_link_keys(void) {
  return 0;
}
#endif

void ble_store_config_conf_init(void) {
  bool changed;

  pbl_bt_prf_store_init();
  // A bonding that cannot be read is not loaded
  (void)nimble_store__prf_sync_load(&changed);
}
