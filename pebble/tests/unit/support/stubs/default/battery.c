/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

PBL_WEAK bool battery_is_usb_connected(void) {
  return false;
}

#include <pebble/services/battery/battery_charger.h>

PBL_WEAK struct observers battery_connection_observers;

#include <pebble/services/battery/battery_state.h>

PBL_WEAK struct observers battery_state_observers;

PBL_WEAK PreciseBatteryChargeState battery_get_precise_charge_state(void) {
  return (PreciseBatteryChargeState){};
}
