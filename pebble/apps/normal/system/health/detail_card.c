/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "detail_card.h"

#include <stddef.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/applib/pbl_std/pbl_std.h>
#include <pebble/applib/platform.h>
#include <pebble/services/activity/health_util.h>
#include <pebble/services/time.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

#define CORNER_RADIUS (3)

#define HEADING_HEIGHT    (35)
#define CHART_BOX_BORDER  (2)
#define CHART_BOX_PADDING (3)
//! Room above the chart for the border and its top range label, which rises above it
#define CHART_BOX_TOP (10)
//! Empty rows between the chart and its heading below
#define CHART_HEADING_GAP (2)

#ifdef HEALTH_DETAIL_LARGE
// Larger fonts and roomier blocks on large displays (e.g. emery, gabbro)
#define BLOCK_HEADING_HEIGHT  (52)
#define BLOCK_SUBTITLE_HEIGHT (30)
#define HEADING_LABEL_HEIGHT  (20)
#define HEADING_VALUE_PAD     (20)
//! Space between the blocks of a page
#define PAGE_GAP (10)
//! Smallest week chart worth showing
#define WEEK_CHART_MIN_HEIGHT (60)
#define WEEK_CHART_BAR_GAP    (6)
#define WEEK_CHART_LABEL_H    (18)
#else
#define BLOCK_HEADING_HEIGHT  HEADING_HEIGHT
#define BLOCK_SUBTITLE_HEIGHT (23)
#define HEADING_LABEL_HEIGHT  (12)
#define HEADING_VALUE_PAD     (12)
#define PAGE_GAP              (5)
#define WEEK_CHART_MIN_HEIGHT (40)
#define WEEK_CHART_BAR_GAP    (4)
#define WEEK_CHART_LABEL_H    (15)
#endif

#if PBL_ROUND
//! Margin above and below a page's content; it is narrowed to fit the circle at either end
#define PAGE_MARGIN (35)
//! Space between the content and the edge of the circle
#define ROUND_EDGE_PAD (4)
//! Room at the sides kept for the page dots
#define ROUND_DOTS_CLEARANCE (14)
#elif defined(HEALTH_DETAIL_LARGE)
//! Margin around the content of a page, the page dots sit in the right one
#define PAGE_MARGIN (10)
#else
#define PAGE_MARGIN (8)
#endif
//! Depth of the torn edge where two pages meet, and the gap between its halves
#define TEAR_DEPTH (5)
#define TEAR_GAP   (2)
//! A button page turn feeds the paper out in this many steps
#define FEED_STEPS   (12)
#define FEED_TICK_MS (20)
//! Ticks per step when printing: lurch, settle, then the head prints the new strip in two passes
#define PRINT_TICKS_PER_STEP (4)
#define PAGE_DOT_RADIUS      (2)
#define PAGE_DOT_SPACING     (9)
#define MAX_NUM_PAGES        (5)

//! How a zone row is laid out: its label and value on one line, its bar below them
typedef struct ZoneRowStyle {
  GFont font;
  int16_t text_dy; //!< Pulls the text up into the font's leading
  int16_t bar_dy;
  int16_t bar_h;
  int16_t row_h;
} ZoneRowStyle;

typedef enum HealthDetailPage {
  HealthDetailPage_Header,
  HealthDetailPage_Chart,
  HealthDetailPage_Summary,
  HealthDetailPage_Zones,
  HealthDetailPage_Extra,
} HealthDetailPage;

typedef struct HealthDetailPages {
  int count;
  HealthDetailPage pages[MAX_NUM_PAGES];
  //! The summary sits above the zones, on their page, rather than on a page of its own
  bool zones_captioned;
} HealthDetailPages;

static void prv_draw_heading(HealthDetailCard *detail_card, GContext *ctx,
                             const HealthDetailHeading *heading, const GRect *rect) {
  const GRect header_rect = *rect;
#if PBL_BW
  if (!gcolor_equal(heading->outline_color, GColorClear)) {
    const GRect inner_rect = grect_inset(header_rect, GEdgeInsets(1));
    const uint16_t inner_corner_radius = CORNER_RADIUS - 1;
    graphics_context_set_stroke_color(ctx, heading->outline_color);
    graphics_draw_round_rect(ctx, &inner_rect, inner_corner_radius);
    graphics_draw_round_rect(ctx, &header_rect, CORNER_RADIUS);
  }
#else
  graphics_context_set_fill_color(ctx, heading->fill_color);
  graphics_fill_round_rect(ctx, &header_rect, CORNER_RADIUS, GCornersAll);
#endif

  const bool has_secondary_heading = heading->secondary_label;

  GRect label_rect = header_rect;
  if (has_secondary_heading) {
    label_rect.size.w /= 2;
  }
  label_rect.size.h = HEADING_LABEL_HEIGHT; // Restrict to a single line

  graphics_context_set_text_color(ctx, gcolor_legible_over(heading->fill_color));

  graphics_draw_text(ctx, heading->primary_label, detail_card->heading_label_font, label_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);

  const int16_t value_rect_y_padding = HEADING_VALUE_PAD;

  GRect value_rect = label_rect;
  value_rect.origin.y += value_rect_y_padding;

  graphics_draw_text(ctx, heading->primary_value, detail_card->heading_value_font, value_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);

  if (!heading->secondary_label) {
    return;
  }

  const int separator_padding = 5;

  GPoint separator_top_point = GPoint(header_rect.origin.x + (header_rect.size.w / 2) - 1,
                                      header_rect.origin.y + separator_padding);
  GPoint separator_bot_point =
      GPoint(separator_top_point.x,
             separator_top_point.y + header_rect.size.h - (separator_padding * 2) - 1);

  graphics_draw_line(ctx, separator_top_point, separator_bot_point);

  // draw another line to make the width 2px
  separator_top_point.x++;
  separator_bot_point.x++;
  graphics_draw_line(ctx, separator_top_point, separator_bot_point);

  label_rect.origin.x += label_rect.size.w;
  value_rect.origin.x += value_rect.size.w;

  graphics_draw_text(ctx, heading->secondary_label, detail_card->heading_label_font, label_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);

  graphics_draw_text(ctx, heading->secondary_value, detail_card->heading_value_font, value_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
}

static void prv_draw_subtitle(HealthDetailCard *detail_card, GContext *ctx,
                              const HealthDetailSubtitle *subtitle, const GRect *rect) {
  GRect subtitle_rect = *rect;
  graphics_context_set_fill_color(ctx, subtitle->fill_color);
  graphics_fill_round_rect(ctx, &subtitle_rect, CORNER_RADIUS, GCornersAll);

  if (!gcolor_equal(subtitle->outline_color, GColorClear)) {
    graphics_context_set_stroke_color(ctx, subtitle->outline_color);
    graphics_draw_round_rect(ctx, &subtitle_rect, CORNER_RADIUS);
  }

  // font offset
  subtitle_rect.origin.y -= 1;

  graphics_context_set_text_color(ctx, gcolor_legible_over(subtitle->fill_color));
  graphics_draw_text(ctx, subtitle->label, detail_card->subtitle_font, subtitle_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
}

//! Headings shown with the chart rather than with the rest of the card
static int prv_num_chart_headings(const HealthDetailCard *detail_card) {
  return (detail_card->chart.draw && detail_card->num_headings > 0) ? 1 : 0;
}

// Pages
///////////

static int16_t prv_page_height(const HealthDetailCard *detail_card) {
  return detail_card->window.layer.bounds.size.h;
}

#if PBL_ROUND
//! A rect centered on the display, as wide as fits the circle over its height
static GRect prv_round_column(const GRect *bounds, int16_t y, int16_t h) {
  const int32_t r = bounds->size.w / 2;
  const int32_t center_y = bounds->size.h / 2;
  const int32_t far_dy = PBL_MAX(PBL_ABS(y - center_y), PBL_ABS(y + h - center_y));
  // Clear of the page dots, where the circle is widest
  const int16_t half_w =
      PBL_MIN(integer_sqrt(PBL_MAX((r * r) - (far_dy * far_dy), 0)) - ROUND_EDGE_PAD,
              r - ROUND_DOTS_CLEARANCE);
  return GRect(r - half_w, y, 2 * half_w, h);
}
#endif

GRect health_detail_card_page_column(const GRect *page, int16_t y, int16_t h) {
#if PBL_ROUND
  const GRect bounds = GRect(0, 0, page->size.w, page->size.h);
  GRect rect = prv_round_column(&bounds, y, h);
#else
  GRect rect = GRect(PAGE_MARGIN, y, page->size.w - (2 * PAGE_MARGIN), h);
#endif
  rect.origin.x += page->origin.x;
  rect.origin.y += page->origin.y;
  return rect;
}

//! Tallest content a page holds
static int16_t prv_page_max_content_height(const HealthDetailCard *detail_card) {
  return prv_page_height(detail_card) - (2 * PAGE_MARGIN);
}

//! Where content of the given height goes on a page: centered inside the margins, and on round
//! displays narrowed to a column that fits the circle
static GRect prv_page_content_rect(const HealthDetailCard *detail_card, int page,
                                   int16_t content_h) {
  const GRect bounds = detail_card->window.layer.bounds;
  content_h = PBL_MIN(content_h, prv_page_max_content_height(detail_card));
  const int16_t y = (bounds.size.h - content_h) / 2;
#if PBL_ROUND
  GRect rect = prv_round_column(&bounds, y, content_h);
#else
  GRect rect = GRect(PAGE_MARGIN, y, bounds.size.w - (2 * PAGE_MARGIN), content_h);
#endif
  rect.origin.y += page * bounds.size.h;
  return rect;
}

static ZoneRowStyle prv_zone_row_style(const HealthDetailCard *detail_card, bool compact) {
#ifdef HEALTH_DETAIL_LARGE
  if (compact) {
    return (ZoneRowStyle){
      .font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
      .text_dy = -4,
      .bar_dy = 19,
      .bar_h = 6,
      .row_h = 25,
    };
  }
  return (ZoneRowStyle){
    .font = detail_card->subtitle_font,
    .text_dy = -2,
    .bar_dy = 28,
    .bar_h = 12,
    .row_h = 40,
  };
#else
  if (compact) {
    return (ZoneRowStyle){
      .font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
      .text_dy = -3,
      .bar_dy = 14,
      .bar_h = 4,
      .row_h = 18,
    };
  }
  return (ZoneRowStyle){
    .font = detail_card->subtitle_font,
    .text_dy = -2,
    .bar_dy = 20,
    .bar_h = 9,
    .row_h = 29,
  };
#endif
}

//! Height of the headings and subtitles that aren't shown with the chart, stacked
static int16_t prv_summary_height(const HealthDetailCard *detail_card) {
  int16_t height = 0;
  int num_blocks = 0;
  for (int i = prv_num_chart_headings(detail_card); i < detail_card->num_headings; i++) {
    if (detail_card->headings[i].primary_label) {
      height += BLOCK_HEADING_HEIGHT;
      num_blocks++;
    }
  }
  for (int i = 0; i < detail_card->num_subtitles; i++) {
    if (detail_card->subtitles[i].label) {
      height += BLOCK_SUBTITLE_HEIGHT;
      num_blocks++;
    }
  }
  return height + (PBL_MAX(num_blocks - 1, 0) * PAGE_GAP);
}

static int16_t prv_zones_height(const HealthDetailCard *detail_card, const ZoneRowStyle *style,
                                int16_t gap) {
  return (detail_card->num_zones * style->row_h) + (PBL_MAX(detail_card->num_zones - 1, 0) * gap);
}

//! Whether the zones fit on their page under the given caption height, in full-size or compact
//! rows
static bool prv_zones_fit(const HealthDetailCard *detail_card, int16_t caption_h, bool compact) {
  const ZoneRowStyle style = prv_zone_row_style(detail_card, compact);
  const int16_t content_h = prv_page_max_content_height(detail_card);
  return (caption_h + prv_zones_height(detail_card, &style, PAGE_GAP)) <= content_h;
}

//! A hero header, the chart, the summary and the zones each get a page; the summary goes above
//! the zones instead when both fit on one page, unless it comes with the week chart
static HealthDetailPages prv_get_pages(const HealthDetailCard *detail_card) {
  HealthDetailPages pages = {};
  if (detail_card->header.draw) {
    pages.pages[pages.count++] = HealthDetailPage_Header;
  }
  if (detail_card->chart.draw) {
    pages.pages[pages.count++] = HealthDetailPage_Chart;
  }

  const int16_t summary_h = prv_summary_height(detail_card);
  const bool has_week_chart = detail_card->show_week_chart && (detail_card->num_zones > 0);
  const bool has_summary = (summary_h > 0) || has_week_chart;
  const bool has_zones = (detail_card->num_zones > 0);

  if (has_summary && has_zones && !has_week_chart &&
      prv_zones_fit(detail_card, summary_h + PAGE_GAP, true /* compact */)) {
    pages.zones_captioned = true;
  } else if (has_summary) {
    pages.pages[pages.count++] = HealthDetailPage_Summary;
  }
  if (has_zones) {
    pages.pages[pages.count++] = HealthDetailPage_Zones;
  }
  if (detail_card->extra_page.draw) {
    pages.pages[pages.count++] = HealthDetailPage_Extra;
  }
  if (pages.count == 0) {
    pages.pages[pages.count++] = HealthDetailPage_Summary;
  }
  return pages;
}

// Blocks
///////////

//! Stacks the summary's headings and subtitles from the top of the rect, returns their bottom
static int16_t prv_draw_summary_blocks(HealthDetailCard *detail_card, GContext *ctx,
                                       const GRect *rect) {
  int16_t y = rect->origin.y;
  for (int i = prv_num_chart_headings(detail_card); i < detail_card->num_headings; i++) {
    const HealthDetailHeading *heading = &detail_card->headings[i];
    if (!heading->primary_label) {
      continue;
    }
    const GRect heading_rect = GRect(rect->origin.x, y, rect->size.w, BLOCK_HEADING_HEIGHT);
    prv_draw_heading(detail_card, ctx, heading, &heading_rect);
    y += BLOCK_HEADING_HEIGHT + PAGE_GAP;
  }
  for (int i = 0; i < detail_card->num_subtitles; i++) {
    const HealthDetailSubtitle *subtitle = &detail_card->subtitles[i];
    if (!subtitle->label) {
      continue;
    }
    const GRect subtitle_rect = GRect(rect->origin.x, y, rect->size.w, BLOCK_SUBTITLE_HEIGHT);
    prv_draw_subtitle(detail_card, ctx, subtitle, &subtitle_rect);
    y += BLOCK_SUBTITLE_HEIGHT + PAGE_GAP;
  }
  return y - PAGE_GAP;
}

static void prv_draw_bar(HealthDetailCard *detail_card, GContext *ctx, const GRect *bar,
                         GColor fill_color, int32_t progress) {
  const int32_t max_progress = detail_card->max_progress;
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite));
  graphics_fill_rect(ctx, bar);

  if (max_progress > 0) {
    GRect fill = *bar;
    fill.size.w = PBL_MIN(bar->size.w * progress / max_progress, bar->size.w);
    graphics_context_set_fill_color(ctx, fill_color);
    graphics_fill_rect(ctx, &fill);

    if (detail_card->daily_avg > 0) {
      const int16_t mark_w = 2;
      const int16_t mark_x =
          PBL_MIN(bar->size.w * detail_card->daily_avg / max_progress, bar->size.w - mark_w);
      const GRect mark = GRect(bar->origin.x + mark_x, bar->origin.y, mark_w, bar->size.h);
      graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack));
      graphics_fill_rect(ctx, &mark);
    }
  }

#if PBL_BW
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_rect(ctx, bar);
#endif
}

static void prv_draw_zone_row(HealthDetailCard *detail_card, GContext *ctx,
                              const HealthDetailZone *zone, const GRect *row,
                              const ZoneRowStyle *style) {
  const GRect text_rect = GRect(row->origin.x, row->origin.y + style->text_dy, row->size.w,
                                style->bar_dy - style->text_dy);
  graphics_context_set_text_color(ctx, gcolor_legible_over(detail_card->bg_color));
  graphics_draw_text(ctx, zone->label, style->font, text_rect, GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, nullptr);
  if (zone->value && zone->value[0]) {
    graphics_draw_text(ctx, zone->value, style->font, text_rect, GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentRight, nullptr);
  }

  if (zone->show_crown) {
    const GSize label_size = app_graphics_text_layout_get_content_size(
        zone->label, style->font, text_rect, GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
    const GSize icon_size = gdraw_command_image_get_bounds_size(detail_card->icon_crown);
    const GPoint icon_offset = GPoint(row->origin.x + label_size.w + 4,
                                      row->origin.y + ((style->bar_dy - icon_size.h) / 2) - 1);
    gdraw_command_image_draw(ctx, detail_card->icon_crown, icon_offset);
  }

  const GRect bar = GRect(row->origin.x, row->origin.y + style->bar_dy, row->size.w, style->bar_h);
  prv_draw_bar(detail_card, ctx, &bar, zone->fill_color, zone->progress);
}

//! Copies the first character of a UTF-8 string
static void prv_copy_first_char(char *buffer, size_t buffer_size, const char *text) {
  size_t len = 0;
  if (text[0]) {
    len = 1;
    while (text[len] && ((text[len] & 0xC0) == 0x80) && (len < buffer_size - 1)) {
      len++;
    }
  }
  memcpy(buffer, text, len);
  buffer[len] = '\0';
}

//! One bar per day, oldest on the left, with a line at the daily average
static void prv_draw_week_chart(HealthDetailCard *detail_card, GContext *ctx, const GRect *rect) {
  const int num_bars = detail_card->num_zones;
  const int32_t max_progress = detail_card->max_progress;
  const int16_t plot_h = rect->size.h - WEEK_CHART_LABEL_H;
  const int16_t base_y = rect->origin.y + plot_h;
  const int16_t bar_w = (rect->size.w - ((num_bars - 1) * WEEK_CHART_BAR_GAP)) / num_bars;
  const int16_t chart_w = (num_bars * bar_w) + ((num_bars - 1) * WEEK_CHART_BAR_GAP);
  const int16_t x0 = rect->origin.x + ((rect->size.w - chart_w) / 2);
  const GColor fg = gcolor_legible_over(detail_card->bg_color);

  for (int i = 0; i < num_bars; i++) {
    const HealthDetailZone *zone = &detail_card->zones[num_bars - 1 - i];
    const bool is_today = (i == num_bars - 1);
    const int16_t x = x0 + (i * (bar_w + WEEK_CHART_BAR_GAP));

    int16_t bar_h = (max_progress > 0) ? (plot_h * zone->progress / max_progress) : 0;
    if (zone->progress > 0) {
      bar_h = PBL_MAX(bar_h, 2);
    }
    const GRect bar = GRect(x, base_y - bar_h, bar_w, bar_h);
#if PBL_COLOR
    graphics_context_set_fill_color(ctx, zone->fill_color);
#else
    graphics_context_set_fill_color(ctx, is_today ? GColorBlack : GColorDarkGray);
#endif
    graphics_fill_rect(ctx, &bar);

    char day[5];
    prv_copy_first_char(day, sizeof(day), zone->label);
    const GRect day_rect = GRect(x - 4, base_y, bar_w + 8, WEEK_CHART_LABEL_H);
    graphics_context_set_text_color(ctx, fg);
    graphics_draw_text(
        ctx, day, fonts_get_system_font(is_today ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_14),
        day_rect, GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
  }

  // Baseline, and the daily average across the bars
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_draw_line(ctx, GPoint(x0, base_y), GPoint(x0 + chart_w - 1, base_y));
  if ((detail_card->daily_avg > 0) && (max_progress > 0)) {
    const int16_t avg_y = base_y - (plot_h * detail_card->daily_avg / max_progress);
    graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack));
    for (int16_t x = x0; x < x0 + chart_w; x += 4) {
      graphics_draw_line(ctx, GPoint(x, avg_y), GPoint(PBL_MIN(x + 1, x0 + chart_w - 1), avg_y));
    }
  }
}

#if PBL_RECT
//! Boxes the chart in with its heading
static void prv_draw_chart_box(HealthDetailCard *detail_card, GContext *ctx, const GRect *box) {
#if PBL_BW
  const GRect inner_rect = grect_inset(*box, GEdgeInsets(1));
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_round_rect(ctx, box, CORNER_RADIUS);
  graphics_draw_round_rect(ctx, &inner_rect, CORNER_RADIUS - 1);
#else
  // The heading draws its own fill over the bottom of the box
  graphics_context_set_fill_color(ctx, detail_card->chart.bg_color);
  graphics_fill_round_rect(ctx, box, CORNER_RADIUS, GCornersAll);
#endif
}
#endif

// Page contents
///////////////////

#if PBL_RECT
//! The chart fills the page, boxed in with its heading at the bottom
static void prv_draw_chart_page(HealthDetailCard *detail_card, GContext *ctx, int page) {
  const GRect box =
      prv_page_content_rect(detail_card, page, prv_page_max_content_height(detail_card));
  const int num_headings = prv_num_chart_headings(detail_card);
  const int16_t heading_h = (num_headings > 0) ? (CHART_HEADING_GAP + BLOCK_HEADING_HEIGHT) : 0;
  const int16_t inset = CHART_BOX_BORDER + CHART_BOX_PADDING;
  const GRect chart_rect = GRect(box.origin.x + inset, box.origin.y + CHART_BOX_TOP,
                                 box.size.w - (2 * inset), box.size.h - CHART_BOX_TOP - heading_h);
  if (num_headings > 0) {
    prv_draw_chart_box(detail_card, ctx, &box);
    const GRect heading_rect = GRect(box.origin.x, grect_get_max_y(&box) - BLOCK_HEADING_HEIGHT,
                                     box.size.w, BLOCK_HEADING_HEIGHT);
    prv_draw_heading(detail_card, ctx, &detail_card->headings[0], &heading_rect);
  }
  detail_card->chart.draw(ctx, &chart_rect, detail_card->chart.context);
}
#else
//! The chart's background fills the page, the heading above the chart, both centered
static void prv_draw_chart_page(HealthDetailCard *detail_card, GContext *ctx, int page) {
  const GRect bounds = detail_card->window.layer.bounds;
  const int16_t page_y = page * bounds.size.h;
  const GRect page_rect = GRect(0, page_y, bounds.size.w, bounds.size.h);
  graphics_context_set_fill_color(ctx, detail_card->chart.bg_color);
  graphics_fill_rect(ctx, &page_rect);

  const bool has_heading = (prv_num_chart_headings(detail_card) > 0);
  const int16_t heading_h = has_heading ? (BLOCK_HEADING_HEIGHT + PAGE_GAP + CHART_BOX_TOP) : 0;
  const int16_t chart_h = detail_card->chart.height;
  const int16_t top_y = (bounds.size.h - heading_h - chart_h) / 2;
  if (has_heading) {
    GRect heading_rect = prv_round_column(&bounds, top_y, BLOCK_HEADING_HEIGHT);
    heading_rect.origin.y += page_y;
    prv_draw_heading(detail_card, ctx, &detail_card->headings[0], &heading_rect);
  }
  GRect chart_rect = prv_round_column(&bounds, top_y + heading_h, chart_h);
  chart_rect.origin.y += page_y;
  detail_card->chart.draw(ctx, &chart_rect, detail_card->chart.context);
}
#endif

//! The summary with the week chart below it filling the page, or the summary alone
static void prv_draw_summary_page(HealthDetailCard *detail_card, GContext *ctx, int page) {
  const int16_t summary_h = prv_summary_height(detail_card);
  const int16_t max_h = prv_page_max_content_height(detail_card);
  const int16_t chart_h = max_h - (summary_h > 0 ? (summary_h + PAGE_GAP) : 0);
  const bool has_week_chart = detail_card->show_week_chart && (detail_card->num_zones > 0) &&
                              (chart_h >= WEEK_CHART_MIN_HEIGHT);

  GRect rect = prv_page_content_rect(detail_card, page, has_week_chart ? max_h : summary_h);
  if (summary_h > 0) {
    rect.origin.y = prv_draw_summary_blocks(detail_card, ctx, &rect) + PAGE_GAP;
  }
  if (has_week_chart) {
    const GRect chart_rect = GRect(rect.origin.x, rect.origin.y, rect.size.w, chart_h);
    prv_draw_week_chart(detail_card, ctx, &chart_rect);
  }
}

//! Zones centered on the page, under the summary if it captions them; zones that don't fit
//! full-size rows get compact ones spread over the page
static void prv_draw_zones_page(HealthDetailCard *detail_card, GContext *ctx, int page,
                                bool captioned) {
  const int16_t caption_h = captioned ? (prv_summary_height(detail_card) + PAGE_GAP) : 0;
  const bool compact = !prv_zones_fit(detail_card, caption_h, false /* compact */);
  const ZoneRowStyle style = prv_zone_row_style(detail_card, compact);
  const int num_zones = detail_card->num_zones;

  int16_t gap = PAGE_GAP;
  if (compact && (num_zones > 1)) {
    const int16_t free_h =
        prv_page_max_content_height(detail_card) - caption_h - (num_zones * style.row_h);
    gap = PBL_CLAMP(free_h / (num_zones - 1), 0, PAGE_GAP);
  }
  const int16_t total_h = caption_h + prv_zones_height(detail_card, &style, gap);

  GRect rect = prv_page_content_rect(detail_card, page, total_h);
  if (captioned) {
    rect.origin.y = prv_draw_summary_blocks(detail_card, ctx, &rect) + PAGE_GAP;
  }
  for (int i = 0; i < num_zones; i++) {
    const GRect row = GRect(rect.origin.x, rect.origin.y, rect.size.w, style.row_h);
    prv_draw_zone_row(detail_card, ctx, &detail_card->zones[i], &row, &style);
    rect.origin.y += style.row_h + gap;
  }
}

static void prv_draw_page(HealthDetailCard *detail_card, GContext *ctx,
                          const HealthDetailPages *pages, int page) {
  switch (pages->pages[page]) {
    case HealthDetailPage_Header: {
      const GRect header_rect =
          GRect(0, page * prv_page_height(detail_card), detail_card->window.layer.bounds.size.w,
                detail_card->header.height);
      detail_card->header.draw(ctx, &header_rect, detail_card->header.context);
      break;
    }
    case HealthDetailPage_Chart:
      prv_draw_chart_page(detail_card, ctx, page);
      break;
    case HealthDetailPage_Summary:
      prv_draw_summary_page(detail_card, ctx, page);
      break;
    case HealthDetailPage_Zones:
      prv_draw_zones_page(detail_card, ctx, page, pages->zones_captioned);
      break;
    case HealthDetailPage_Extra: {
      const int16_t page_h = prv_page_height(detail_card);
      const GRect page_rect =
          GRect(0, page * page_h, detail_card->window.layer.bounds.size.w, page_h);
      detail_card->extra_page.draw(ctx, &page_rect, detail_card->extra_page.context);
      break;
    }
  }
}

static uint32_t prv_tear_rand(uint32_t *seed) {
  *seed = ((*seed * 1103515245) + 12345) & 0x7fffffff;
  return *seed;
}

//! The torn edge where two pages meet at content row \a y: a jagged gap with frayed edges
static void prv_draw_tear(GContext *ctx, int16_t y, int16_t w, GColor bg) {
  const GColor gap = PBL_IF_COLOR_ELSE(GColorBlack, gcolor_legible_over(bg));
  uint32_t seed = 7 + w;
  bool up = true;
  int16_t x0 = 0;
  int16_t p0 = prv_tear_rand(&seed) % 2;
  while (x0 < w) {
    const int16_t x1 = x0 + 2 + (prv_tear_rand(&seed) % 4);
    up = !up;
    const int16_t p1 = up ? (prv_tear_rand(&seed) % 2) : TEAR_DEPTH - (prv_tear_rand(&seed) % 2);
    for (int16_t x = x0; x < x1 && x < w; x++) {
      const int16_t p = p0 + (((p1 - p0) * (x - x0)) + ((x1 - x0) / 2)) / (x1 - x0);
      const int16_t top = y - (TEAR_DEPTH - p);
      graphics_context_set_fill_color(ctx, gap);
      graphics_fill_rect(ctx, &GRect(x, top, 1, TEAR_DEPTH + TEAR_GAP));
#if PBL_COLOR
      graphics_context_set_stroke_color(ctx, GColorLightGray);
      graphics_draw_pixel(ctx, GPoint(x, top - 1));
      graphics_draw_pixel(ctx, GPoint(x, top + TEAR_DEPTH + TEAR_GAP));
#endif
    }
    x0 = x1;
    p0 = p1;
  }
}

static void prv_health_detail_scroll_layer_update_proc(Layer *layer, GContext *ctx) {
  ScrollLayer *scroll_layer = (ScrollLayer *)layer->parent;
  HealthDetailCard *detail_card = (HealthDetailCard *)scroll_layer->context;

  const HealthDetailPages pages = prv_get_pages(detail_card);
  for (int i = 0; i < pages.count; i++) {
    prv_draw_page(detail_card, ctx, &pages, i);
  }

  const int16_t w = layer->bounds.size.w;
  const int16_t page_h = prv_page_height(detail_card);
  if (detail_card->feed_timer && (detail_card->feed_dir > 0)) {
    // Paper the head hasn't printed yet is blank
    const int16_t bottom = detail_card->feed_y + page_h + 1;
    if (bottom > detail_card->print_line) {
      graphics_context_set_fill_color(ctx, detail_card->bg_color);
      graphics_fill_rect(ctx,
                         &GRect(detail_card->print_sweep, detail_card->print_line,
                                w - detail_card->print_sweep, bottom - detail_card->print_line));
    }
  }
  for (int i = 1; i < pages.count; i++) {
    prv_draw_tear(ctx, i * page_h, w, detail_card->bg_color);
  }

  scroll_layer_set_content_size(
      &detail_card->scroll_layer,
      GSize(layer->bounds.size.w, pages.count * prv_page_height(detail_card)));
}

//! A dot per page down the right edge, the current page's filled
static void prv_page_dots_update_proc(Layer *layer, GContext *ctx) {
  HealthDetailCard *detail_card =
      (HealthDetailCard *)((uint8_t *)layer - offsetof(HealthDetailCard, page_dots_layer));
  const HealthDetailPages pages = prv_get_pages(detail_card);
  if (pages.count < 2) {
    return;
  }

  const int16_t page_h = prv_page_height(detail_card);
  const int16_t offset_y = -scroll_layer_get_content_offset(&detail_card->scroll_layer).y;
  const int current = PBL_CLAMP((offset_y + (page_h / 2)) / page_h, 0, pages.count - 1);

  // Hugging the edge, clear of the page's content
  const int16_t x = layer->bounds.size.w - PAGE_DOT_RADIUS - PBL_IF_ROUND_ELSE(6, 1);
  const int16_t top_y = (layer->bounds.size.h - ((pages.count - 1) * PAGE_DOT_SPACING)) / 2;
  const GColor fg = gcolor_legible_over(detail_card->bg_color);
  for (int i = 0; i < pages.count; i++) {
    const GPoint center = GPoint(x, top_y + (i * PAGE_DOT_SPACING));
    if (i == current) {
      graphics_context_set_fill_color(ctx, fg);
      graphics_fill_circle(ctx, center, PAGE_DOT_RADIUS);
    } else {
#if PBL_COLOR
      graphics_context_set_fill_color(ctx, GColorDarkGray);
      graphics_fill_circle(ctx, center, PAGE_DOT_RADIUS);
#else
      graphics_context_set_stroke_color(ctx, fg);
      graphics_draw_circle(ctx, center, PAGE_DOT_RADIUS);
#endif
    }
  }
}

static void prv_feed_stop(HealthDetailCard *detail_card) {
  if (detail_card->feed_timer) {
    app_timer_cancel(detail_card->feed_timer);
    detail_card->feed_timer = NULL;
  }
  layer_mark_dirty(&detail_card->scroll_layer.content_sublayer);
}

static void prv_feed_set_offset(HealthDetailCard *detail_card, int16_t y) {
  detail_card->feed_y = y;
  scroll_layer_set_content_offset(&detail_card->scroll_layer, GPoint(0, -y), false);
}

static void prv_feed_tick(void *context) {
  HealthDetailCard *detail_card = context;
  detail_card->feed_timer = NULL;
  const int16_t page_h = prv_page_height(detail_card);
  const int16_t step = (page_h + FEED_STEPS - 1) / FEED_STEPS;
  bool done;
  if (detail_card->feed_dir < 0) {
    prv_feed_set_offset(detail_card, PBL_MAX(detail_card->feed_target, detail_card->feed_y - step));
    done = (detail_card->feed_y == detail_card->feed_target);
  } else {
    switch (detail_card->feed_tick++ % PRINT_TICKS_PER_STEP) {
      case 0: {
        // Lurch a pixel past the step, a fresh strip of blank paper
        const int16_t next = PBL_MIN(detail_card->feed_target, detail_card->feed_y + step);
        detail_card->print_sweep = 0;
        prv_feed_set_offset(detail_card, (next < detail_card->feed_target) ? (next + 1) : next);
        detail_card->feed_y = next;
        break;
      }
      case 1:
        prv_feed_set_offset(detail_card, detail_card->feed_y);
        break;
      case 2:
        detail_card->print_sweep = detail_card->window.layer.bounds.size.w / 2;
        break;
      default:
        detail_card->print_sweep = detail_card->window.layer.bounds.size.w;
        detail_card->print_line = detail_card->feed_y + page_h;
        break;
    }
    layer_mark_dirty(&detail_card->scroll_layer.content_sublayer);
    done = (detail_card->feed_y == detail_card->feed_target) &&
           ((detail_card->feed_tick % PRINT_TICKS_PER_STEP) == 0);
  }
  if (!done) {
    detail_card->feed_timer = app_timer_register(FEED_TICK_MS, prv_feed_tick, detail_card);
  }
}

static void prv_feed_page(HealthDetailCard *detail_card, int dir) {
  const int16_t page_h = prv_page_height(detail_card);
  if (detail_card->feed_timer) {
    // Finish the running turn at once
    prv_feed_stop(detail_card);
    prv_feed_set_offset(detail_card, detail_card->feed_target);
  }
  const int16_t y = -scroll_layer_get_content_offset(&detail_card->scroll_layer).y;
  const int current = (y + (page_h / 2)) / page_h;
  const int next = current + dir;
  if (next < 0 || next >= prv_get_pages(detail_card).count) {
    return;
  }
  detail_card->feed_y = current * page_h;
  detail_card->feed_target = next * page_h;
  detail_card->feed_dir = dir;
  detail_card->feed_tick = 0;
  detail_card->print_line = detail_card->feed_y + page_h;
  detail_card->print_sweep = detail_card->window.layer.bounds.size.w;
  detail_card->feed_timer = app_timer_register(0, prv_feed_tick, detail_card);
}

static void prv_up_click_handler(ClickRecognizerRef recognizer, void *context) {
  prv_feed_page(context, -1);
}

static void prv_down_click_handler(ClickRecognizerRef recognizer, void *context) {
  prv_feed_page(context, 1);
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_up_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_down_click_handler);
  window_set_click_context(BUTTON_ID_UP, context);
  window_set_click_context(BUTTON_ID_DOWN, context);
}

static void prv_content_offset_changed(ScrollLayer *scroll_layer, void *context) {
  HealthDetailCard *detail_card = context;
  layer_mark_dirty(&detail_card->page_dots_layer);
  // A touch drag takes over from a running feed
  if (detail_card->feed_timer &&
      (-scroll_layer_get_content_offset(scroll_layer).y != detail_card->feed_y)) {
    prv_feed_stop(detail_card);
  }
}

static void prv_dark_mode_change_handler(void *data, void *context) {
  HealthDetailCard *detail_card = context;
  detail_card->bg_color = system_theme_get_bg_color();
  window_set_background_color(&detail_card->window, detail_card->bg_color);
}

static void prv_configure(HealthDetailCard *detail_card, const HealthDetailCardConfig *config) {
  if (!detail_card || !config) {
    return;
  }
  detail_card->bg_color = config->bg_follows_theme ? system_theme_get_bg_color() : config->bg_color;
  window_set_background_color(&detail_card->window, detail_card->bg_color);
  if (config->bg_follows_theme && !detail_card->dark_mode_subscriber.fn) {
    detail_card->dark_mode_subscriber = (struct pbl_wire_subscriber){
      .chan = &dark_mode_chan,
      .fn = prv_dark_mode_change_handler,
      .context = detail_card,
    };
    pbl_wire_subscribe(&detail_card->dark_mode_subscriber);
  }
  if (config->num_headings) {
    detail_card->num_headings = config->num_headings;
    detail_card->headings = config->headings;
  }
  if (config->num_subtitles) {
    detail_card->num_subtitles = config->num_subtitles;
    detail_card->subtitles = config->subtitles;
  }
  detail_card->daily_avg = config->daily_avg;
  detail_card->max_progress = PBL_MAX(config->weekly_max, detail_card->daily_avg);
  detail_card->max_progress = detail_card->max_progress * 11 / 10; // add 10%;
  if (config->num_zones) {
    detail_card->num_zones = config->num_zones;
    detail_card->zones = config->zones;
  }
  detail_card->show_week_chart = config->show_week_chart;
  if (config->chart) {
    detail_card->chart = *config->chart;
  }
  if (config->header) {
    detail_card->header = *config->header;
  }
  if (config->extra_page) {
    detail_card->extra_page = *config->extra_page;
  }
  if (config->data) {
    detail_card->data = config->data;
  }
}

HealthDetailCard *health_detail_card_create(const HealthDetailCardConfig *config) {
  HealthDetailCard *detail_card = app_zalloc_check(sizeof(HealthDetailCard));
  window_init(&detail_card->window, WINDOW_NAME("Health Detail Card"));
  prv_configure(detail_card, config);
  GRect window_frame = detail_card->window.layer.frame;
  // setup scroll layer, which moves a page at a time
  scroll_layer_init(&detail_card->scroll_layer, &window_frame);
  scroll_layer_set_click_config_onto_window(&detail_card->scroll_layer, &detail_card->window);
  scroll_layer_set_context(&detail_card->scroll_layer, detail_card);
  scroll_layer_set_callbacks(&detail_card->scroll_layer,
                             (ScrollLayerCallbacks){
                               .click_config_provider = prv_click_config_provider,
                               .content_offset_changed_handler = prv_content_offset_changed,
                             });
  scroll_layer_set_paging(&detail_card->scroll_layer, true);
  layer_add_child(&detail_card->window.layer, (Layer *)&detail_card->scroll_layer);
  layer_set_update_proc(&detail_card->scroll_layer.content_sublayer,
                        prv_health_detail_scroll_layer_update_proc);

  layer_init(&detail_card->page_dots_layer, &window_frame);
  layer_set_update_proc(&detail_card->page_dots_layer, prv_page_dots_update_proc);
  layer_add_child(&detail_card->window.layer, &detail_card->page_dots_layer);
  inverter_layer_init_bw_dark_mode(&detail_card->dark_mode_inverter, &window_frame);
  layer_add_child(&detail_card->window.layer, &detail_card->dark_mode_inverter.layer);
  detail_card->icon_crown = gdraw_command_image_create_with_resource(RESOURCE_ID_HEALTH_APP_CROWN);
#ifdef HEALTH_DETAIL_LARGE
  detail_card->heading_label_font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  detail_card->heading_value_font = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
  detail_card->subtitle_font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
#else
  detail_card->heading_label_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  detail_card->heading_value_font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  detail_card->subtitle_font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
#endif
  return detail_card;
}

void health_detail_card_destroy(HealthDetailCard *detail_card) {
  if (!detail_card) {
    return;
  }
  if (detail_card->dark_mode_subscriber.fn) {
    pbl_wire_unsubscribe(&detail_card->dark_mode_subscriber);
  }
  if (detail_card->feed_timer) {
    app_timer_cancel(detail_card->feed_timer);
  }
  gdraw_command_image_destroy(detail_card->icon_crown);
  layer_deinit(&detail_card->page_dots_layer);
  scroll_layer_deinit(&detail_card->scroll_layer);
  pbl_i18n_free_all(detail_card);
  app_free(detail_card);
}

void health_detail_card_set_render_day_zones(HealthDetailZone *zones, int16_t *num_zones,
                                             int32_t *weekly_max, bool format_hours_and_minutes,
                                             bool show_crown, GColor fill_color,
                                             GColor today_fill_color, int32_t *day_data,
                                             void *i18n_owner) {
  time_t time_utc = pbl_realtime();
  struct pbl_tm time_tm;

  int max_data = 0;
  int crown_index = 0;

  *num_zones = PBL_DAY_PER_WEEK;

  for (int i = 0; i < *num_zones; i++) {
    pbl_localtime_r(&time_utc, &time_tm);

    const bool is_today = (i == 0);

    zones[i] = (HealthDetailZone){
      .label = app_zalloc_check(HEALTH_DETAIL_ZONE_TEXT_SIZE),
      .value = app_zalloc_check(HEALTH_DETAIL_ZONE_TEXT_SIZE),
      .progress = day_data[i],
      .fill_color = is_today ? today_fill_color : fill_color,
      .hide_typical = is_today,
    };

    if (i == 0) {
      strncpy(zones[i].label, pbl_i18n_get("Today", i18n_owner), HEALTH_DETAIL_ZONE_TEXT_SIZE - 1);
    } else {
      pbl_strftime_r(zones[i].label, HEALTH_DETAIL_ZONE_TEXT_SIZE, "%a", &time_tm);
    }

    if (day_data[i] > 0) {
      if (format_hours_and_minutes) {
        health_util_format_hours_and_minutes(zones[i].value, HEALTH_DETAIL_ZONE_TEXT_SIZE,
                                             day_data[i], i18n_owner);
      } else {
        snprintf(zones[i].value, HEALTH_DETAIL_ZONE_TEXT_SIZE, "%" PRId32, day_data[i]);
      }
    }

    if (day_data[i] > *weekly_max) {
      *weekly_max = day_data[i];
    }

    if (day_data[i] > max_data) {
      max_data = day_data[i];
      crown_index = i;
    }

    time_utc -= PBL_SEC_PER_DAY;
  }

  if (crown_index && show_crown) {
    zones[crown_index].show_crown = true;
  }
}

void health_detail_card_free_zones(HealthDetailZone *zones, int16_t num_zones) {
  for (int i = 0; i < num_zones; i++) {
    app_free(zones[i].label);
    app_free(zones[i].value);
  }
}
