/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/app_fetch_endpoint.h>

PBL_WEAK struct pbl_wire_channel app_fetch_chan;

bool PBL_WEAK app_fetch_in_progress(void) {
  return false;
}

void PBL_WEAK app_fetch_cancel_from_sys_work(AppInstallId app_id) {
}

void PBL_WEAK app_fetch_binaries(const Uuid *uuid, AppInstallId app_id, bool has_worker) {
}

void PBL_WEAK app_fetch_handle_put_bytes(const struct put_bytes_report *pb_event) {
}
