/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/i18n/i18n.h>
#include <pbl/util/math.h>
#include <pbl/util/time.h>

#include <pebble/services/clock.h>
#include <pebble/ui/date_time_selection_window_private.h>

static const int MIN_SELECTABLE_YEAR = 2010;

int date_time_selection_step_hour(int hour, int delta) {
  return positive_modulo(hour + delta, 24);
}

int date_time_selection_step_minute(int minute, int delta) {
  return positive_modulo(minute + delta, 60);
}

int date_time_selection_step_day(int year, int month, int day, int delta) {
  bool is_leap_year = pbl_time_is_leap_year(year + PBL_TM_YEAR_ORIGIN);
  // This function expects Jan == 0, but pbl_time_days_in_month expects Jan == 1
  int max_days = pbl_time_days_in_month(month + 1, is_leap_year);
  // This functions expects the first day of the month is 1, but the modulo expects the first day of
  // the month is 0 (based off the mday element of the "tm" struct)
  return positive_modulo(day - 1 + delta, max_days) + 1;
}

int date_time_selection_step_month(int month, int delta) {
  return positive_modulo(month + delta, 12);
}

int date_time_selection_truncate_date(int year, int month, int day) {
  bool is_leap_year = pbl_time_is_leap_year(year + PBL_TM_YEAR_ORIGIN);

  // pbl_time_days_in_month expects Jan == 1, but this function expects Jan == 0
  int max_days = pbl_time_days_in_month(month + 1, is_leap_year);
  return PBL_MIN(day, max_days);
}

int date_time_selection_step_year(int year, int delta) {
  // Up to the year the clock can be set in
  const time_t max = clock_get_max_settable_time();
  struct pbl_tm max_tm;
  pbl_gmtime_r(&max, &max_tm);

  year += delta;
  return PBL_CLAMP(year, MIN_SELECTABLE_YEAR - PBL_TM_YEAR_ORIGIN, max_tm.tm_year);
}

char *date_time_selection_get_text(TimeData *data, TimeInputIndex index, char *buf) {
  switch (index) {
    case TimeInputIndexHour: {
      const bool is24h = clock_is_24h_style();
      const unsigned hour = pbl_time_display_hour(data->hour % 24, is24h);
      snprintf(buf, 3, is24h ? "%02u" : "%u", hour);
      return buf;
    }
    case TimeInputIndexMinute:
      snprintf(buf, 3, "%02u", data->minute % 60);
      return buf;
    case TimeInputIndexAMPM: // We should only get this in 12h style
      if (data->hour < 12) {
        pbl_i18n_get_with_buffer("AM", buf, 3);
      } else {
        pbl_i18n_get_with_buffer("PM", buf, 3);
      }
      return buf;
    default:
      return "";
  }
}

void date_time_handle_time_change(TimeData *data, TimeInputIndex index, int delta) {
  switch (index) {
    case TimeInputIndexHour:
      data->hour = date_time_selection_step_hour(data->hour, delta);
      break;
    case TimeInputIndexMinute:
      data->minute = date_time_selection_step_minute(data->minute, delta);
      break;
    case TimeInputIndexAMPM: // We should only get this in 12h style
      data->hour = date_time_selection_step_hour(data->hour, 12 * delta);
      break;
  }
}

void date_time_selection_text_layer_init(Layer *window_layer, TextLayer *text_layer,
                                         const GFont font) {
  text_layer_init_with_parameters(text_layer, &GRectZero, nullptr, font, GColorBlack, GColorClear,
                                  GTextAlignmentCenter, GTextOverflowModeTrailingEllipsis);
  text_layer_set_text_color_follows_theme(text_layer);
  layer_add_child(window_layer, &text_layer->layer);
  layer_set_hidden(&text_layer->layer, true);
}
