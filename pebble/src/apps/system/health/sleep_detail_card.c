/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sleep_detail_card.h"

#include "detail_card.h"

#include <stdio.h>

#include <pbl/i18n/i18n.h>
#include <pbl/util/math.h>
#include <pbl/util/units.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/pbl_std/pbl_std.h>
#include <pebble/services/activity/health_util.h>
#include <pebble/services/clock.h>

typedef struct HealthSleepDetailCard {
  HealthData *health_data;
  int32_t daily_avg;
  int32_t weekly_max;

  int16_t num_zones;
  HealthDetailZone zones[MAX_NUM_ZONES];
} HealthSleepDetailCardData;

#define BG_COLOR PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorWhite)

// Stage colors, shared by the hypnogram and the deep sleep block
#define AWAKE_COLOR PBL_IF_COLOR_ELSE(GColorSunsetOrange, GColorWhite)
#define LIGHT_COLOR PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorDarkGray)
#define DEEP_COLOR  PBL_IF_COLOR_ELSE(GColorBlueMoon, GColorBlack)

#define CORNER_RADIUS (3)

#ifdef HEALTH_DETAIL_LARGE
#define CAPTION_FONT FONT_KEY_GOTHIC_18_BOLD
#define CAPTION_H    (20)
#define TIME_DY      (4)
#define TIME_H       (34)
//! Shorter on round displays, keeping the blocks below it clear of the narrowing circle
#define HYPNOGRAM_H      PBL_IF_ROUND_ELSE(60, 76)
#define LANE_LABEL_W     (42)
#define BLOCK_H          (56)
#define BLOCK_LABEL_DY   (5)
#define BLOCK_VALUE_DY   (22)
#define BLOCK_VALUE_FONT FONT_KEY_GOTHIC_24_BOLD
#define HERO_GAP         (8)
#define HERO_BLOCK_GAP   (8)
#else
#define CAPTION_FONT     FONT_KEY_GOTHIC_14_BOLD
#define CAPTION_H        (16)
#define TIME_DY          (3)
#define TIME_H           (22)
#define HYPNOGRAM_H      (54)
#define LANE_LABEL_W     (40)
#define BLOCK_H          (40)
#define BLOCK_LABEL_DY   (1)
#define BLOCK_VALUE_DY   (14)
#define BLOCK_VALUE_FONT FONT_KEY_GOTHIC_18_BOLD
#define HERO_GAP         (4)
#define HERO_BLOCK_GAP   (6)
#endif

#ifdef HEALTH_DETAIL_LARGE
#define DEEP_SLEEP_LABEL "DEEP SLEEP"
#else
//! The block is too narrow for "DEEP SLEEP"; its color matches the deep lane
#define DEEP_SLEEP_LABEL "DEEP"
#endif

typedef enum SleepStage {
  SleepStage_Awake,
  SleepStage_Light,
  SleepStage_Deep,
  SleepStageCount,
} SleepStage;

//! Last night: from falling asleep in the first sleep session to waking from the last one
typedef struct SleepNight {
  time_t start;
  time_t end;
} SleepNight;

static bool prv_get_night(HealthData *health_data, SleepNight *night) {
  const int num_sessions = health_data_sleep_get_num_sessions(health_data);
  const ActivitySession *sessions = health_data_sleep_get_sessions(health_data);
  *night = (SleepNight){};
  for (int i = 0; i < num_sessions; i++) {
    const ActivitySession *session = &sessions[i];
    if (session->type != ActivitySessionType_Sleep || session->length_min == 0) {
      continue;
    }
    const time_t end = session->start_utc + (session->length_min * PBL_SEC_PER_MIN);
    if (night->end == 0 || session->start_utc < night->start) {
      night->start = session->start_utc;
    }
    night->end = PBL_MAX(night->end, end);
  }
  return night->end > night->start;
}

//! LECO number fonts have no letters, so a 12h time with AM/PM falls back to Gothic
static GFont prv_time_font(const char *text) {
#ifdef HEALTH_DETAIL_LARGE
  for (const char *c = text; *c; c++) {
    const char ch = *c;
    if (!((ch >= '0' && ch <= '9') || ch == ':' || ch == '-')) {
      return fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
    }
  }
  return fonts_get_system_font(FONT_KEY_LECO_32_BOLD_NUMBERS);
#else
  return fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
#endif
}

static void prv_format_session(char *buffer, size_t buffer_size, int32_t sleep_start,
                               int32_t sleep_end) {
  // There's no session when either time is unset; a night without sleep can also come back as
  // the same start and end time
  if (sleep_start <= 0 || sleep_end <= 0 || sleep_start == sleep_end) {
    strncpy(buffer, EN_DASH, buffer_size);
    return;
  }
  int pos = clock_format_time(buffer, buffer_size, sleep_start / PBL_SEC_PER_HOUR,
                              (sleep_start % PBL_SEC_PER_HOUR) / PBL_SEC_PER_MIN, false);
  pos += snprintf(buffer + pos, buffer_size - pos, "-");
  clock_format_time(buffer + pos, buffer_size - pos, sleep_end / PBL_SEC_PER_HOUR,
                    (sleep_end % PBL_SEC_PER_HOUR) / PBL_SEC_PER_MIN, false);
}

// Hypnogram
//////////////

typedef struct Hypnogram {
  GRect plot;
  int16_t lane_h;
  SleepNight night;
} Hypnogram;

static int16_t prv_time_to_x(const Hypnogram *hypnogram, time_t time) {
  const time_t clamped = PBL_CLAMP(time, hypnogram->night.start, hypnogram->night.end);
  const int32_t span = hypnogram->night.end - hypnogram->night.start;
  return hypnogram->plot.origin.x +
         (int16_t)((int64_t)(clamped - hypnogram->night.start) * hypnogram->plot.size.w / span);
}

static void prv_fill_stage(GContext *ctx, const Hypnogram *hypnogram, SleepStage stage,
                           time_t start, time_t end, GColor color) {
  const int16_t x0 = prv_time_to_x(hypnogram, start);
  const int16_t x1 = PBL_MAX(prv_time_to_x(hypnogram, end), x0 + 1);
  const GRect rect = GRect(x0, hypnogram->plot.origin.y + (stage * hypnogram->lane_h) + 1, x1 - x0,
                           hypnogram->lane_h - 2);
  graphics_context_set_fill_color(ctx, color);
  graphics_fill_rect(ctx, &rect);
#if PBL_BW
  if (stage == SleepStage_Awake) {
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_draw_rect(ctx, &rect);
  }
#endif
}

//! A dotted guide along the middle of a lane
static void prv_draw_guide(GContext *ctx, const Hypnogram *hypnogram, SleepStage stage, int16_t x0,
                           int16_t x1) {
  const int16_t y =
      hypnogram->plot.origin.y + (stage * hypnogram->lane_h) + (hypnogram->lane_h / 2);
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  // Aligned to the plot, so redrawn stretches line up with the rest
  const int16_t first_x = x0 + ((3 - ((x0 - hypnogram->plot.origin.x) % 3)) % 3);
  for (int16_t x = first_x; x < x1; x += 3) {
    graphics_draw_pixel(ctx, GPoint(x, y));
  }
}

//! The stages of the night over time, a lane per stage: light while in a sleep session, deep
//! while restful within it, awake in the gaps between sessions
static void prv_draw_hypnogram(GContext *ctx, const GRect *rect, HealthData *health_data,
                               void *i18n_owner) {
  const GColor fg = gcolor_legible_over(BG_COLOR);
  Hypnogram hypnogram = {
    .plot = GRect(rect->origin.x + LANE_LABEL_W, rect->origin.y, rect->size.w - LANE_LABEL_W,
                  rect->size.h),
    .lane_h = rect->size.h / SleepStageCount,
  };

  const char *labels[SleepStageCount] = {
    [SleepStage_Awake] = pbl_i18n_get("Awake", i18n_owner),
    [SleepStage_Light] = pbl_i18n_get("Light", i18n_owner),
    [SleepStage_Deep] = pbl_i18n_get("Deep", i18n_owner),
  };
  GFont label_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  graphics_context_set_text_color(ctx, fg);
  for (int stage = 0; stage < SleepStageCount; stage++) {
    const int16_t lane_y = rect->origin.y + (stage * hypnogram.lane_h);
    const GRect label_rect =
        GRect(rect->origin.x, lane_y + ((hypnogram.lane_h - 18) / 2), LANE_LABEL_W - 4, 18);
    graphics_draw_text(ctx, labels[stage], label_font, label_rect, GTextOverflowModeFill,
                       GTextAlignmentLeft, nullptr);

    prv_draw_guide(ctx, &hypnogram, stage, hypnogram.plot.origin.x,
                   grect_get_max_x(&hypnogram.plot));
  }

  if (!prv_get_night(health_data, &hypnogram.night)) {
    return;
  }

  const int num_sessions = health_data_sleep_get_num_sessions(health_data);
  const ActivitySession *sessions = health_data_sleep_get_sessions(health_data);

  // Light through each sleep session, awake in the gaps between them
  time_t previous_end = 0;
  for (int i = 0; i < num_sessions; i++) {
    const ActivitySession *session = &sessions[i];
    if (session->type != ActivitySessionType_Sleep || session->length_min == 0) {
      continue;
    }
    const time_t end = session->start_utc + (session->length_min * PBL_SEC_PER_MIN);
    if (previous_end && session->start_utc > previous_end) {
      prv_fill_stage(ctx, &hypnogram, SleepStage_Awake, previous_end, session->start_utc,
                     AWAKE_COLOR);
    }
    prv_fill_stage(ctx, &hypnogram, SleepStage_Light, session->start_utc, end, LIGHT_COLOR);
    previous_end = PBL_MAX(previous_end, end);
  }

  // Deep while restful, taking that stretch out of the light lane
  for (int i = 0; i < num_sessions; i++) {
    const ActivitySession *session = &sessions[i];
    if (session->type != ActivitySessionType_RestfulSleep || session->length_min == 0) {
      continue;
    }
    const time_t end = session->start_utc + (session->length_min * PBL_SEC_PER_MIN);
    prv_fill_stage(ctx, &hypnogram, SleepStage_Light, session->start_utc, end, BG_COLOR);
    prv_draw_guide(
        ctx, &hypnogram, SleepStage_Light, prv_time_to_x(&hypnogram, session->start_utc),
        PBL_MAX(prv_time_to_x(&hypnogram, end), prv_time_to_x(&hypnogram, session->start_utc) + 1));
    prv_fill_stage(ctx, &hypnogram, SleepStage_Deep, session->start_utc, end, DEEP_COLOR);
  }
}

// Hero page
//////////////

static void prv_draw_stat_block(GContext *ctx, const GRect *block, GColor fill_color,
                                const char *label, int32_t value_seconds, void *i18n_owner) {
  graphics_context_set_fill_color(ctx, fill_color);
  graphics_fill_round_rect(ctx, block, CORNER_RADIUS, GCornersAll);
#if PBL_BW
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_round_rect(ctx, block, CORNER_RADIUS);
#endif

  graphics_context_set_text_color(ctx, gcolor_legible_over(fill_color));
  const GRect label_rect =
      GRect(block->origin.x, block->origin.y + BLOCK_LABEL_DY, block->size.w, 16);
  graphics_draw_text(ctx, label, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), label_rect,
                     GTextOverflowModeFill, GTextAlignmentCenter, nullptr);

  char value[32];
  if (value_seconds > 0) {
    health_util_format_hours_and_minutes(value, sizeof(value), value_seconds, i18n_owner);
  } else {
    strncpy(value, EN_DASH, sizeof(value));
  }
  const GRect value_rect = GRect(block->origin.x, block->origin.y + BLOCK_VALUE_DY, block->size.w,
                                 block->size.h - BLOCK_VALUE_DY);
  graphics_draw_text(ctx, value, fonts_get_system_font(BLOCK_VALUE_FONT), value_rect,
                     GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
}

//! Last night's session: its time range, its stages over time, then deep sleep and the 30 day
//! average. The day by day list follows on the next page.
static void prv_draw_hero(GContext *ctx, const GRect *page, void *context) {
  HealthSleepDetailCardData *card_data = context;
  HealthData *health_data = card_data->health_data;
  const GColor fg = gcolor_legible_over(BG_COLOR);

  const int16_t total_h =
      CAPTION_H + TIME_H + HERO_GAP + HYPNOGRAM_H + HERO_BLOCK_GAP + HERO_GAP + BLOCK_H;
  int16_t y = (page->size.h - total_h) / 2;

  graphics_context_set_text_color(ctx, fg);
  const GRect caption_rect = health_detail_card_page_column(page, y, CAPTION_H);
  graphics_draw_text(ctx, pbl_i18n_get("SLEEP SESSION", card_data),
                     fonts_get_system_font(CAPTION_FONT), caption_rect, GTextOverflowModeFill,
                     GTextAlignmentCenter, nullptr);
  y += CAPTION_H;

  char time_text[24];
  prv_format_session(time_text, sizeof(time_text), health_data_sleep_get_start_time(health_data),
                     health_data_sleep_get_end_time(health_data));
  GRect time_rect = health_detail_card_page_column(page, y, TIME_H);
  time_rect.origin.y -= TIME_DY;
  graphics_draw_text(ctx, time_text, prv_time_font(time_text), time_rect, GTextOverflowModeFill,
                     GTextAlignmentCenter, nullptr);
  y += TIME_H + HERO_GAP;

  const GRect hypnogram_rect = health_detail_card_page_column(page, y, HYPNOGRAM_H);
  prv_draw_hypnogram(ctx, &hypnogram_rect, health_data, card_data);
  y += HYPNOGRAM_H + HERO_BLOCK_GAP + HERO_GAP;

  const GRect blocks = health_detail_card_page_column(page, y, BLOCK_H);
  const int16_t block_w = (blocks.size.w - HERO_BLOCK_GAP) / 2;
  const GRect left_block = GRect(blocks.origin.x, blocks.origin.y, block_w, BLOCK_H);
  const GRect right_block =
      GRect(grect_get_max_x(&blocks) - block_w, blocks.origin.y, block_w, BLOCK_H);
  prv_draw_stat_block(ctx, &left_block, PBL_IF_COLOR_ELSE(DEEP_COLOR, GColorWhite),
                      pbl_i18n_get(DEEP_SLEEP_LABEL, card_data),
                      health_data_current_deep_sleep_get(health_data), card_data);
  prv_draw_stat_block(ctx, &right_block, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite),
                      pbl_i18n_get("30 DAY", card_data), card_data->daily_avg, card_data);
}

Window *health_sleep_detail_card_create(HealthData *health_data) {
  HealthSleepDetailCardData *card_data = app_zalloc_check(sizeof(HealthSleepDetailCardData));

  card_data->health_data = health_data;
  card_data->daily_avg = health_data_sleep_get_monthly_average(health_data);

  const GColor fill_color = PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorDarkGray);
  const GColor today_fill_color = PBL_IF_COLOR_ELSE(GColorElectricBlue, GColorDarkGray);

  health_detail_card_set_render_day_zones(
      card_data->zones, &card_data->num_zones, &card_data->weekly_max,
      true /* format hours and minutes */, false /* show crown */, fill_color, today_fill_color,
      health_data_sleep_get(health_data), card_data);

  const HealthDetailCardConfig config = {
    .daily_avg = card_data->daily_avg,
    .weekly_max = card_data->weekly_max,
    .bg_color = BG_COLOR,
    .num_zones = card_data->num_zones,
    .zones = card_data->zones,
    .header =
        &(HealthDetailHeader){
          .height = PBL_DISPLAY_HEIGHT,
          .draw = prv_draw_hero,
          .context = card_data,
        },
    .data = card_data,
  };

  return (Window *)health_detail_card_create(&config);
}

void health_sleep_detail_card_destroy(Window *window) {
  HealthDetailCard *card = (HealthDetailCard *)window;
  HealthSleepDetailCardData *card_data = card->data;
  health_detail_card_free_zones(card_data->zones, card_data->num_zones);
  pbl_i18n_free_all(card_data);
  app_free(card_data);
  health_detail_card_destroy(card);
}
