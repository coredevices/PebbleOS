/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/app_session.h>

void PBL_WEAK app_session_capabilities_evict(const Uuid *app_uuid) {
}

void PBL_WEAK app_session_get_system_capabilities(struct pbl_pp_capabilities *capabilities_out) {
  capabilities_out->flags = 0;
}

PBL_WEAK struct pbl_wire_channel app_session_system_capabilities_chan;
