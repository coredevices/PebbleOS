/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

PBL_WEAK bool firmware_update_is_in_progress(void) {
  return false;
}

#include <pebble/services/firmware_update.h>

PBL_WEAK void firmware_update_handle_message(const struct firmware_update_msg *msg) {
}

PBL_WEAK void firmware_update_handle_put_bytes(const struct put_bytes_report *event) {
}
