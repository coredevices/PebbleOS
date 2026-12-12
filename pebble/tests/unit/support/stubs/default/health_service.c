/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/health_service.h>

PBL_WEAK bool health_service_private_get_metric_history(HealthMetric metric, uint32_t history_len,
                                                        int32_t *history) {
  return false;
}

PBL_WEAK bool health_service_private_non_zero_filter(int index, int32_t value,
                                                     void *tm_weekday_ref) {
  return false;
}

PBL_WEAK bool health_service_private_weekday_filter(int index, int32_t value,
                                                    void *tm_weekday_ref) {
  return false;
}

PBL_WEAK bool health_service_private_weekend_filter(int index, int32_t value,
                                                    void *tm_weekday_ref) {
  return false;
}

PBL_WEAK HealthValue health_service_sum_today(HealthMetric metric) {
  return 0;
}

PBL_WEAK HealthValue health_service_peek_current_value(HealthMetric metric) {
  return 0;
}

PBL_WEAK bool health_service_set_heart_rate_sample_period(uint16_t interval_sec) {
  return false;
}

PBL_WEAK bool health_service_events_subscribe(HealthEventHandler handler, void *context) {
  return false;
}

PBL_WEAK bool health_service_events_unsubscribe(void) {
  return false;
}

PBL_WEAK HealthValue health_service_sum_averaged(HealthMetric metric, pbl_time32_t time_start,
                                                 pbl_time32_t time_end,
                                                 HealthServiceTimeScope scope) {
  return 0;
}

PBL_WEAK uint32_t health_service_get_minute_history(HealthMinuteData *minute_data,
                                                    uint32_t max_records, pbl_time32_t *time_start,
                                                    pbl_time32_t *time_end) {
  return 0;
}
