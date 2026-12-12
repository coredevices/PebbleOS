/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/notifications/ancs/ancs.h>

PBL_WEAK void ancs_perform_action(uint32_t notification_uid, uint8_t action_id) {
}

PBL_WEAK struct pbl_wire_channel ancs_disconnected_chan;
