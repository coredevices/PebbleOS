/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/services/battery/battery_curve.h>

//! This call is used internally with PreciseBatteryChargeState
//! So must remove low_power_threshold to get correct remaining hours
//! before low_power_mode is triggered
uint32_t battery_curve_get_hours_remaining(uint32_t percent_remaining) {
  if (percent_remaining <= CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT) {
    return 0;
  }
  percent_remaining -= CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT;
  return ((CONFIG_SERVICE_BATTERY_CAPACITY_HOURS * percent_remaining) / 100);
}

//! This call is used internally with PreciseBatteryChargeState
//! So must add low_power_threshold to get percentage in terms of
//! PreciseBatteryChargeState (which includes low_power_mode)
uint32_t battery_curve_get_percent_remaining(uint32_t hours) {
  return ((hours * 100) / CONFIG_SERVICE_BATTERY_CAPACITY_HOURS) +
         CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT;
}
