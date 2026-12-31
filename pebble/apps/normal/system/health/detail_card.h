/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "data.h"
#include "progress.h"

#include <pbl/wire/wire.h>

#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/gdraw_command_image.h>
#include <pebble/applib/platform.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/inverter_layer.h>
#include <pebble/ui/ui.h>

#define MAX_NUM_HEADINGS  (2)
#define MAX_NUM_SUBTITLES (2)
#define MAX_NUM_ZONES     (7)

//! Size of a zone's label and value buffers
#define HEALTH_DETAIL_ZONE_TEXT_SIZE (32)

//! Large displays (e.g. emery, gabbro) get larger fonts and roomier blocks
#if PBL_DISPLAY_HEIGHT > LEGACY_2X_DISP_ROWS
#define HEALTH_DETAIL_LARGE 1
#endif

typedef struct HealthDetailHeading {
  char *primary_label;
  char *primary_value;
  char *secondary_label;
  char *secondary_value;
  GColor fill_color;
  GColor outline_color;
} HealthDetailHeading;

typedef struct HealthDetailSubtitle {
  char *label;
  GColor fill_color;
  GColor outline_color;
} HealthDetailSubtitle;

typedef struct HealthDetailZone {
  char *label;
  char *value; //!< Shown after the label, right-aligned on rectangular displays; may be empty
  bool show_crown;
  bool hide_typical;
  GColor fill_color;
  HealthProgressBarValue progress;
} HealthDetailZone;

typedef void (*HealthDetailChartDrawCallback)(GContext *ctx, const GRect *bounds, void *context);

//! A chart on a page of its own with the first heading: on rectangular displays boxed in, filling
//! the page, with the heading below it; on round displays centered, with the heading above it
typedef struct HealthDetailChart {
  int16_t height;  //!< Round displays only, rectangular ones fill the page
  GColor bg_color; //!< Fill behind the chart
  HealthDetailChartDrawCallback draw;
  void *context;
} HealthDetailChart;

typedef void (*HealthDetailPageDrawCallback)(GContext *ctx, const GRect *bounds, void *context);

//! A page of its own drawn ahead of everything else (a hero page)
typedef struct HealthDetailHeader {
  int16_t height;
  HealthDetailPageDrawCallback draw;
  void *context;
} HealthDetailHeader;

//! A page of its own drawn after everything else
typedef struct HealthDetailExtraPage {
  HealthDetailPageDrawCallback draw;
  void *context;
} HealthDetailExtraPage;

typedef struct HealthDetailCardConfig {
  GColor bg_color;
  //! Use the system theme's background instead of bg_color, following dark mode flips
  bool bg_follows_theme;
  int16_t num_headings;
  HealthDetailHeading *headings;
  int16_t num_subtitles;
  HealthDetailSubtitle *subtitles;
  int32_t daily_avg;
  int32_t weekly_max;
  int16_t num_zones;
  HealthDetailZone *zones;
  //! Chart the zones, one bar per day, under the headings and subtitles
  bool show_week_chart;
  const HealthDetailChart *chart;          //!< Optional, NULL for none
  const HealthDetailHeader *header;        //!< Optional, NULL for none
  const HealthDetailExtraPage *extra_page; //!< Optional, NULL for none
  void *data;
} HealthDetailCardConfig;

typedef struct HealthDetailCard {
  Window window;
  ScrollLayer scroll_layer;
  Layer page_dots_layer;
  InverterLayer dark_mode_inverter;

  GColor bg_color;
  struct pbl_wire_subscriber
      dark_mode_subscriber; //!< Only added if the background follows the theme

  int16_t num_headings;
  HealthDetailHeading *headings;

  int16_t num_subtitles;
  HealthDetailSubtitle *subtitles;

  GFont heading_label_font;
  GFont heading_value_font;
  GFont subtitle_font;

  GDrawCommandImage *icon_crown;

  int32_t daily_avg;
  int32_t max_progress;

  int16_t num_zones;
  HealthDetailZone *zones;
  bool show_week_chart;

  HealthDetailChart chart;          //!< No chart when draw is NULL
  HealthDetailHeader header;        //!< No header when draw is NULL
  HealthDetailExtraPage extra_page; //!< No extra page when draw is NULL

  //! A button page turn feeds the paper a step at a time, printing each new strip
  AppTimer *feed_timer;
  int16_t feed_y;      //!< Content offset of the current step
  int16_t feed_target; //!< Content offset the feed stops at
  int16_t print_line;  //!< Content rows from here down are still blank paper
  int16_t print_sweep; //!< Columns of the newest strip printed so far
  uint8_t feed_tick;
  int8_t feed_dir; //!< 1 feeds out and prints, -1 feeds back

  void *data;
} HealthDetailCard;

//! Creates a HealthDetailCard
HealthDetailCard *health_detail_card_create(const HealthDetailCardConfig *config);

//! Destroys a HealthDetailCard
void health_detail_card_destroy(HealthDetailCard *detail_card);

//! Sets the zones for any daily history (steps/sleep)
//! @param zones pointer to the HealthDetailZone to be set
//! @param num_zones number of zones in the pointer
//! @param weekly_max pointer to the weekly max to be set
//! @param format_hours_and_minutes whether to a format the values for hours and minutes in label
//! @param show_crown whether to set the `show_crown` in the zone with weekly max
//! @param fill_color color to fill all the progress bars with except today
//! @param today_fill_color color to fill the today progress bar with
//! @param day_data pointer to the daily history data
//! @param i18n_owner pointer to the i18n owner
void health_detail_card_set_render_day_zones(HealthDetailZone *zones, int16_t *num_zones,
                                             int32_t *weekly_max, bool format_hours_and_minutes,
                                             bool show_crown, GColor fill_color,
                                             GColor today_fill_color, int32_t *day_data,
                                             void *i18n_owner);

//! Where content spanning the given rows of a page goes: inside the page's margins, and on round
//! displays narrowed to fit the circle
//! @param page the page, as passed to a HealthDetailPageDrawCallback
//! @param y the top of the content, relative to the page
//! @param h the height of the content
GRect health_detail_card_page_column(const GRect *page, int16_t y, int16_t h);

//! Frees the labels and values of zones set by health_detail_card_set_render_day_zones
void health_detail_card_free_zones(HealthDetailZone *zones, int16_t num_zones);
