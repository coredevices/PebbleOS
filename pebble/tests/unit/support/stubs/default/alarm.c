/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <time.h>

#include <pbl/kernel/compiler.h>

#include <pebble/services/alarms/alarm.h>

PBL_WEAK struct pbl_wire_channel alarm_chan;
PBL_WEAK struct pbl_wire_channel alarm_updated_chan;

bool PBL_WEAK alarm_get_next_enabled_alarm(time_t *next_alarm_time_out) {
  return false;
}

bool PBL_WEAK alarm_is_next_enabled_alarm_smart(void) {
  return false;
}
