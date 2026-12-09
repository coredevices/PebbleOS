/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/services/alarms/alarm.h>
#include <pebble/services/vibes/gentle_wake_ramp.h>

uint8_t gentle_wake_ramp_get_percent(unsigned int elapsed_s) {
  const unsigned int range = 100 - GENTLE_WAKE_RAMP_START_PERCENT;
  const unsigned int elapsed =
      (elapsed_s < ALARM_GENTLE_WAKE_RAMP_S) ? elapsed_s : ALARM_GENTLE_WAKE_RAMP_S;
  // Divides by the ramp length, so the strength reaches exactly 100 at its end.
  return GENTLE_WAKE_RAMP_START_PERCENT + ((range * elapsed) / ALARM_GENTLE_WAKE_RAMP_S);
}
