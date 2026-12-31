/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "activity_detail_card.h"

#include "detail_card.h"

#include <stdio.h>

#include <pbl/i18n/i18n.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/apps/system/workout/utils.h>
#include <pebble/services/activity/health_util.h>
#include <pebble/services/activity/workout_service.h>
#include <pebble/services/clock.h>

//! Workouts that fit on a page
#define MAX_NUM_WORKOUTS PBL_IF_ROUND_ELSE(3, 4)
#ifdef HEALTH_DETAIL_LARGE
#define WORKOUT_TITLE_H    (26)
#define WORKOUT_ROW_H      (44)
#define WORKOUT_NAME_H     (26)
#define WORKOUT_TITLE_FONT FONT_KEY_GOTHIC_18_BOLD
#define WORKOUT_NAME_FONT  FONT_KEY_GOTHIC_24_BOLD
#define WORKOUT_INFO_FONT  FONT_KEY_GOTHIC_18
#else
#define WORKOUT_TITLE_H    (18)
#define WORKOUT_ROW_H      (32)
#define WORKOUT_NAME_H     (18)
#define WORKOUT_TITLE_FONT FONT_KEY_GOTHIC_14_BOLD
#define WORKOUT_NAME_FONT  FONT_KEY_GOTHIC_18_BOLD
#define WORKOUT_INFO_FONT  FONT_KEY_GOTHIC_14
#endif

typedef struct HealthActivityDetailCard {
  int32_t daily_avg;
  int32_t weekly_max;

  int16_t num_headings;
  HealthDetailHeading headings[MAX_NUM_HEADINGS];

  int16_t num_subtitles;
  HealthDetailSubtitle subtitles[MAX_NUM_SUBTITLES];

  int16_t num_zones;
  HealthDetailZone zones[MAX_NUM_ZONES];

  int16_t num_workouts;
  ActivitySession workouts[MAX_NUM_WORKOUTS]; //!< Latest first
} HealthActivityDetailCardData;

static void prv_set_calories(char *buffer, size_t buffer_size, int32_t current_calories,
                             void *i18n_owner) {
  if (current_calories == 0) {
    strncpy(buffer, EN_DASH, buffer_size);
    return;
  }

  snprintf(buffer, buffer_size, "%" PRId32 "%s", current_calories,
           pbl_i18n_get("kcal", i18n_owner));
}

static void prv_set_distance(char *buffer, size_t buffer_size, int32_t current_distance_meters) {
  if (current_distance_meters == 0) {
    strncpy(buffer, EN_DASH, buffer_size);
    return;
  }

  const int conversion_factor = health_util_get_distance_factor();
  const char *units_string =
      health_util_get_distance_string(pbl_i18n_noop("mi"), pbl_i18n_noop("km"));

  char distance_buffer[HEALTH_WHOLE_AND_DECIMAL_LENGTH];
  health_util_format_whole_and_decimal(distance_buffer, HEALTH_WHOLE_AND_DECIMAL_LENGTH,
                                       current_distance_meters, conversion_factor);

  snprintf(buffer, buffer_size, "%s%s", distance_buffer, units_string);
}

static void prv_set_avg(char *buffer, size_t buffer_size, int32_t daily_avg, void *i18n_owner) {
  int pos = 0;

  pos += snprintf(buffer, buffer_size, "%s", pbl_i18n_get("30 DAY AVG", i18n_owner));

  if (daily_avg > 0) {
    snprintf(buffer + pos, buffer_size - pos, " %" PRId32, daily_avg);
  } else {
    snprintf(buffer + pos, buffer_size - pos, " " EN_DASH);
  }
}

//! Keeps the latest finished workouts of the day. Only the ones the user started: walks and runs
//! the watch detects by itself are sessions of the same types, and would push the real workouts out
static void prv_set_workouts(HealthActivityDetailCardData *card_data,
                             const HealthData *health_data) {
  for (uint32_t i = 0; i < health_data->num_activity_sessions; i++) {
    const ActivitySession *session = &health_data->activity_sessions[i];
    if (!session->manual || session->ongoing ||
        !workout_service_is_workout_type_supported(session->type)) {
      continue;
    }
    int pos = card_data->num_workouts;
    while (pos > 0 && card_data->workouts[pos - 1].start_utc < session->start_utc) {
      pos--;
    }
    if (pos == MAX_NUM_WORKOUTS) {
      continue;
    }
    card_data->num_workouts = PBL_MIN(card_data->num_workouts + 1, MAX_NUM_WORKOUTS);
    for (int j = card_data->num_workouts - 1; j > pos; j--) {
      card_data->workouts[j] = card_data->workouts[j - 1];
    }
    card_data->workouts[pos] = *session;
  }
}

static void prv_draw_workout_text(GContext *ctx, const char *text, const char *font_key,
                                  const GRect *rect, GTextAlignment alignment, GColor color) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(font_key), *rect,
                     GTextOverflowModeTrailingEllipsis, alignment, nullptr);
}

//! Each workout's name and duration, over its start time and calories
static void prv_draw_workouts(GContext *ctx, const GRect *bounds, void *context) {
  const HealthActivityDetailCardData *card_data = context;
  const GColor fg = PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack);
  const GColor title_color = PBL_IF_COLOR_ELSE(GColorScreaminGreen, GColorBlack);
  const GColor info_color = PBL_IF_COLOR_ELSE(GColorLightGray, GColorBlack);

  const int16_t height = WORKOUT_TITLE_H + (card_data->num_workouts * WORKOUT_ROW_H);
  int16_t y = (bounds->size.h - height) / 2;
  GRect rect = health_detail_card_page_column(bounds, y, WORKOUT_TITLE_H);
  prv_draw_workout_text(ctx, pbl_i18n_get("TODAY'S WORKOUTS", context), WORKOUT_TITLE_FONT, &rect,
                        GTextAlignmentCenter, title_color);
  y += WORKOUT_TITLE_H;

  // One column for all rows, so they line up on round displays too
  const GRect column =
      health_detail_card_page_column(bounds, y, card_data->num_workouts * WORKOUT_ROW_H);
  for (int i = 0; i < card_data->num_workouts; i++, y += WORKOUT_ROW_H) {
    const ActivitySession *workout = &card_data->workouts[i];
    char text[32];

    rect = GRect(column.origin.x, bounds->origin.y + y, column.size.w, WORKOUT_ROW_H);
    GRect info_rect = rect;
    info_rect.origin.y += WORKOUT_NAME_H - 2;
    info_rect.size.h -= WORKOUT_NAME_H - 2;

    health_util_format_hours_and_minutes(text, sizeof(text), workout->length_min * PBL_SEC_PER_MIN,
                                         context);
    const GSize duration_size = graphics_text_layout_get_max_used_size(
        ctx, text, fonts_get_system_font(WORKOUT_NAME_FONT), rect, GTextOverflowModeFill,
        GTextAlignmentRight, nullptr);
    prv_draw_workout_text(ctx, text, WORKOUT_NAME_FONT, &rect, GTextAlignmentRight, fg);

    GRect name_rect =
        GRect(rect.origin.x, rect.origin.y, rect.size.w - duration_size.w - 4, WORKOUT_NAME_H + 4);
    prv_draw_workout_text(ctx,
                          pbl_i18n_get(workout_utils_get_name_for_activity(workout->type), context),
                          WORKOUT_NAME_FONT, &name_rect, GTextAlignmentLeft, fg);

    clock_copy_time_string_timestamp(text, sizeof(text), workout->start_utc);
    prv_draw_workout_text(ctx, text, WORKOUT_INFO_FONT, &info_rect, GTextAlignmentLeft, info_color);

    if (workout->step_data.active_kcalories > 0) {
      snprintf(text, sizeof(text), "%u %s", (unsigned)workout->step_data.active_kcalories,
               pbl_i18n_get("kcal", context));
      prv_draw_workout_text(ctx, text, WORKOUT_INFO_FONT, &info_rect, GTextAlignmentRight,
                            info_color);
    }
  }
}

Window *health_activity_detail_card_create(HealthData *health_data) {
  HealthActivityDetailCardData *card_data = app_zalloc_check(sizeof(HealthActivityDetailCardData));

  card_data->daily_avg = health_data_steps_get_monthly_average(health_data);

  const GColor fill_color = PBL_IF_COLOR_ELSE(GColorIslamicGreen, GColorDarkGray);
  const GColor today_fill_color = PBL_IF_COLOR_ELSE(GColorScreaminGreen, GColorDarkGray);

  health_detail_card_set_render_day_zones(
      card_data->zones, &card_data->num_zones, &card_data->weekly_max,
      false /* format hours and minutes */, true /* show crown */, fill_color, today_fill_color,
      health_data_steps_get(health_data), card_data);

  const size_t buffer_len = 32;

  HealthDetailHeading *heading = &card_data->headings[card_data->num_headings++];

  *heading = (HealthDetailHeading){
    .primary_label = (char *)pbl_i18n_get("CALORIES", card_data),
    .primary_value = app_zalloc_check(buffer_len),
    .secondary_label = (char *)pbl_i18n_get("DISTANCE", card_data),
    .secondary_value = app_zalloc_check(buffer_len),
    .fill_color = GColorWhite,
    .outline_color = PBL_IF_COLOR_ELSE(GColorClear, GColorBlack),
  };

  prv_set_calories(heading->primary_value, buffer_len,
                   health_data_current_calories_get(health_data), card_data);

  prv_set_distance(heading->secondary_value, buffer_len,
                   health_data_current_distance_meters_get(health_data));

  HealthDetailSubtitle *subtitle = &card_data->subtitles[card_data->num_subtitles++];

  *subtitle = (HealthDetailSubtitle){
    .label = app_zalloc_check(buffer_len),
    .fill_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack),
  };

  prv_set_avg(subtitle->label, buffer_len, card_data->daily_avg, card_data);

  prv_set_workouts(card_data, health_data);
  const HealthDetailExtraPage workouts = {.draw = prv_draw_workouts, .context = card_data};

  const HealthDetailCardConfig config = {
    .num_headings = card_data->num_headings,
    .headings = card_data->headings,
    .num_subtitles = card_data->num_subtitles,
    .subtitles = card_data->subtitles,
    .daily_avg = card_data->daily_avg,
    .weekly_max = card_data->weekly_max,
    .bg_color = PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite),
    .num_zones = card_data->num_zones,
    .zones = card_data->zones,
    .show_week_chart = true,
    .extra_page = card_data->num_workouts ? &workouts : nullptr,
    .data = card_data,
  };

  return (Window *)health_detail_card_create(&config);
}

void health_activity_detail_card_destroy(Window *window) {
  HealthDetailCard *card = (HealthDetailCard *)window;
  HealthActivityDetailCardData *card_data = card->data;
  for (int i = 0; i < card_data->num_headings; i++) {
    app_free(card_data->headings[i].primary_value);
    app_free(card_data->headings[i].secondary_value);
  }
  for (int i = 0; i < card_data->num_subtitles; i++) {
    app_free(card_data->subtitles[i].label);
  }
  health_detail_card_free_zones(card_data->zones, card_data->num_zones);
  pbl_i18n_free_all(card_data);
  app_free(card_data);
  health_detail_card_destroy(card);
}
