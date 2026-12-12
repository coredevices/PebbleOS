/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/events.h>
#include <pebble/services/blob_db/api.h>

int PBL_WEAK blob_db_delete(BlobDBId db_id, const uint8_t *key, int key_len) {
  return 0;
}

void PBL_WEAK blob_db_event_put(enum BlobDBEventType type, BlobDBId db_id, const uint8_t *key,
                                int key_len) {
}

PBL_WEAK struct pbl_wire_channel blob_db_chan;

bool PBL_WEAK blob_db_get_change(void *data, struct blob_db_change *change) {
  return false;
}
