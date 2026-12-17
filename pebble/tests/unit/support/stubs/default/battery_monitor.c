/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/battery/battery_monitor.h>

PBL_WEAK bool battery_monitor_critical_lockout(void) {
  return false;
}
