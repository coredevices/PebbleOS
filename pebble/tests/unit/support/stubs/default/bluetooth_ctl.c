/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/bluetooth/bluetooth_ctl.h>

PBL_WEAK struct pbl_wire_channel bt_state_chan;

bool PBL_WEAK bt_ctl_is_airplane_mode_on(void) {
  return false;
}
