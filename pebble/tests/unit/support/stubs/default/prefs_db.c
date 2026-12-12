/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/blob_db/prefs_db.h>

PBL_WEAK void prefs_db_init(void) {
  return;
}

PBL_WEAK int prefs_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  return 0;
}

PBL_WEAK int prefs_db_get_len(const uint8_t *key, int key_len) {
  return 1;
}

PBL_WEAK int prefs_db_read(const uint8_t *key, int key_len, uint8_t *val_out, int val_len) {
  return 0;
}

PBL_WEAK int prefs_db_delete(const uint8_t *key, int key_len) {
  return 0;
}

PBL_WEAK int prefs_db_flush(void) {
  return 0;
}
