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

#include <applib/app_malloc.h>
#include <applib/pbl_std/pbl_std.h>
#include <applib/platform.h>
#include <kernel/events.h>
#include <pebble/services/activity/health_util.h>
#include <pebble/services/time.h>
#include <resource/resource_ids.auto.h>
#include <shell/prefs.h>
#include <shell/system_theme.h>

#define CORNER_RADIUS (3)

#define HEADING_HEIGHT    (35)
#define CHART_BOX_BORDER  (2)
#define CHART_BOX_PADDING (3)
//! Room above the chart for the border and its top range label, which rises above it
#define CHART_BOX_TOP (10)
//! Empty rows between the chart and its heading below
#define CHART_HEADING_GAP (2)

#ifdef HEALTH_DETAIL_TALL_RECT
// Larger fonts and roomier rows on tall rectangular displays (e.g. emery)
#define RECT_HEADING_HEIGHT  (52)
#define RECT_SUBTITLE_HEIGHT (30)
#define HEADING_LABEL_HEIGHT (20)
#define HEADING_VALUE_PAD    (20)
#else
#define RECT_HEADING_HEIGHT  HEADING_HEIGHT
#define RECT_SUBTITLE_HEIGHT (23)
#define HEADING_LABEL_HEIGHT (12)
#define HEADING_VALUE_PAD    (12)
#endif

#if PBL_RECT
#ifdef HEALTH_DETAIL_TALL_RECT
//! Margin around the content of a page, the page dots sit in the right one
#define PAGE_MARGIN (10)
//! Space between the blocks of a page
#define PAGE_GAP (10)
//! Smallest week chart worth showing
#define WEEK_CHART_MIN_HEIGHT (60)
#define WEEK_CHART_BAR_GAP    (6)
#define WEEK_CHART_LABEL_H    (18)
#else
#define PAGE_MARGIN           (8)
#define PAGE_GAP              (5)
#define WEEK_CHART_MIN_HEIGHT (40)
#define WEEK_CHART_BAR_GAP    (4)
#define WEEK_CHART_LABEL_H    (15)
#endif
#define PAGE_DOT_RADIUS  (2)
#define PAGE_DOT_SPACING (9)
#define MAX_NUM_PAGES    (4)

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
} HealthDetailPage;

typedef struct HealthDetailPages {
  int count;
  HealthDetailPage pages[MAX_NUM_PAGES];
  //! The summary sits above the zones, on their page, rather than on a page of its own
  bool zones_captioned;
} HealthDetailPages;
#endif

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
  subtitle_rect.origin.y -= PBL_IF_RECT_ELSE(1, 3);

  graphics_context_set_text_color(ctx, gcolor_legible_over(subtitle->fill_color));
  graphics_draw_text(ctx, subtitle->label, detail_card->subtitle_font, subtitle_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
}

//! Headings shown with the chart rather than with the rest of the card
static int prv_num_chart_headings(const HealthDetailCard *detail_card) {
  return (detail_card->chart.draw && detail_card->num_headings > 0) ? 1 : 0;
}

#if PBL_RECT
// Pages
///////////

static int16_t prv_page_height(const HealthDetailCard *detail_card) {
  return detail_card->window.layer.bounds.size.h;
}

//! The content area of a page, inside its margins
static GRect prv_page_content_rect(const HealthDetailCard *detail_card, int page) {
  const GRect bounds = detail_card->window.layer.bounds;
  GRect rect = grect_inset(bounds, GEdgeInsets(PAGE_MARGIN));
  rect.origin.y += page * bounds.size.h;
  return rect;
}

static ZoneRowStyle prv_zone_row_style(const HealthDetailCard *detail_card, bool compact) {
#ifdef HEALTH_DETAIL_TALL_RECT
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
      height += RECT_HEADING_HEIGHT;
      num_blocks++;
    }
  }
  for (int i = 0; i < detail_card->num_subtitles; i++) {
    if (detail_card->subtitles[i].label) {
      height += RECT_SUBTITLE_HEIGHT;
      num_blocks++;
    }
  }
  return height + (PBL_MAX(num_blocks - 1, 0) * PAGE_GAP);
}

static int16_t prv_zones_height(const HealthDetailCard *detail_card, const ZoneRowStyle *style,
                                int16_t gap) {
  return (detail_card->num_zones * style->row_h) + (PBL_MAX(detail_card->num_zones - 1, 0) * gap);
}

//! Whether the zones get their full-size rows on their page, under the given caption height
static bool prv_zones_fit_roomy(const HealthDetailCard *detail_card, int16_t caption_h) {
  const ZoneRowStyle style = prv_zone_row_style(detail_card, false);
  const int16_t content_h = prv_page_height(detail_card) - (2 * PAGE_MARGIN);
  return (caption_h + prv_zones_height(detail_card, &style, PAGE_GAP)) <= content_h;
}

//! A hero header, the chart, the summary and the zones each get a page; the summary goes above
//! the zones instead when both fit on one page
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
      prv_zones_fit_roomy(detail_card, summary_h + PAGE_GAP)) {
    pages.zones_captioned = true;
  } else if (has_summary) {
    pages.pages[pages.count++] = HealthDetailPage_Summary;
  }
  if (has_zones) {
    pages.pages[pages.count++] = HealthDetailPage_Zones;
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
    const GRect heading_rect = GRect(rect->origin.x, y, rect->size.w, RECT_HEADING_HEIGHT);
    prv_draw_heading(detail_card, ctx, heading, &heading_rect);
    y += RECT_HEADING_HEIGHT + PAGE_GAP;
  }
  for (int i = 0; i < detail_card->num_subtitles; i++) {
    const HealthDetailSubtitle *subtitle = &detail_card->subtitles[i];
    if (!subtitle->label) {
      continue;
    }
    const GRect subtitle_rect = GRect(rect->origin.x, y, rect->size.w, RECT_SUBTITLE_HEIGHT);
    prv_draw_subtitle(detail_card, ctx, subtitle, &subtitle_rect);
    y += RECT_SUBTITLE_HEIGHT + PAGE_GAP;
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

// Page contents
///////////////////

//! The chart fills the page, with its heading at the bottom
static void prv_draw_chart_page(HealthDetailCard *detail_card, GContext *ctx, const GRect *box) {
  const int num_headings = prv_num_chart_headings(detail_card);
  const int16_t heading_h = (num_headings > 0) ? (CHART_HEADING_GAP + RECT_HEADING_HEIGHT) : 0;
  const int16_t inset = CHART_BOX_BORDER + CHART_BOX_PADDING;
  const GRect chart_rect =
      GRect(box->origin.x + inset, box->origin.y + CHART_BOX_TOP, box->size.w - (2 * inset),
            box->size.h - CHART_BOX_TOP - heading_h);
  if (num_headings > 0) {
    prv_draw_chart_box(detail_card, ctx, box);
    const GRect heading_rect = GRect(box->origin.x, grect_get_max_y(box) - RECT_HEADING_HEIGHT,
                                     box->size.w, RECT_HEADING_HEIGHT);
    prv_draw_heading(detail_card, ctx, &detail_card->headings[0], &heading_rect);
  }
  detail_card->chart.draw(ctx, &chart_rect, detail_card->chart.context);
}

//! The summary at the top with the week chart filling the rest, or the summary centered alone
static void prv_draw_summary_page(HealthDetailCard *detail_card, GContext *ctx,
                                  const GRect *content) {
  const int16_t summary_h = prv_summary_height(detail_card);
  const int16_t chart_h = content->size.h - (summary_h > 0 ? (summary_h + PAGE_GAP) : 0);
  const bool has_week_chart = detail_card->show_week_chart && (detail_card->num_zones > 0) &&
                              (chart_h >= WEEK_CHART_MIN_HEIGHT);

  GRect rect = *content;
  if (!has_week_chart) {
    rect.origin.y += (content->size.h - summary_h) / 2;
  }
  if (summary_h > 0) {
    rect.origin.y = prv_draw_summary_blocks(detail_card, ctx, &rect) + PAGE_GAP;
  }
  if (has_week_chart) {
    const GRect chart_rect = GRect(content->origin.x, rect.origin.y, content->size.w, chart_h);
    prv_draw_week_chart(detail_card, ctx, &chart_rect);
  }
}

//! Zones centered on the page, under the summary if it captions them; days that don't fit
//! full-size rows get compact ones spread over the page
static void prv_draw_zones_page(HealthDetailCard *detail_card, GContext *ctx, const GRect *content,
                                bool captioned) {
  const int16_t caption_h = captioned ? (prv_summary_height(detail_card) + PAGE_GAP) : 0;
  const bool compact = !prv_zones_fit_roomy(detail_card, caption_h);
  const ZoneRowStyle style = prv_zone_row_style(detail_card, compact);
  const int num_zones = detail_card->num_zones;

  int16_t gap = PAGE_GAP;
  if (compact && (num_zones > 1)) {
    const int16_t free_h = content->size.h - caption_h - (num_zones * style.row_h);
    gap = PBL_CLAMP(free_h / (num_zones - 1), 0, PAGE_GAP);
  }
  const int16_t total_h = caption_h + prv_zones_height(detail_card, &style, gap);

  GRect rect = *content;
  rect.origin.y += PBL_MAX((content->size.h - total_h) / 2, 0);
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
  const GRect content = prv_page_content_rect(detail_card, page);
  switch (pages->pages[page]) {
    case HealthDetailPage_Header: {
      const GRect header_rect =
          GRect(0, page * prv_page_height(detail_card), detail_card->window.layer.bounds.size.w,
                detail_card->header.height);
      detail_card->header.draw(ctx, &header_rect, detail_card->header.context);
      break;
    }
    case HealthDetailPage_Chart:
      prv_draw_chart_page(detail_card, ctx, &content);
      break;
    case HealthDetailPage_Summary:
      prv_draw_summary_page(detail_card, ctx, &content);
      break;
    case HealthDetailPage_Zones:
      prv_draw_zones_page(detail_card, ctx, &content, pages->zones_captioned);
      break;
  }
}

static void prv_health_detail_scroll_layer_update_proc(Layer *layer, GContext *ctx) {
  ScrollLayer *scroll_layer = (ScrollLayer *)layer->parent;
  HealthDetailCard *detail_card = (HealthDetailCard *)scroll_layer->context;

  const HealthDetailPages pages = prv_get_pages(detail_card);
  for (int i = 0; i < pages.count; i++) {
    prv_draw_page(detail_card, ctx, &pages, i);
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
  const int16_t x = layer->bounds.size.w - PAGE_DOT_RADIUS - 1;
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

static void prv_content_offset_changed(ScrollLayer *scroll_layer, void *context) {
  HealthDetailCard *detail_card = context;
  layer_mark_dirty(&detail_card->page_dots_layer);
}
#endif // PBL_RECT

#if PBL_ROUND
static void prv_draw_headings(HealthDetailCard *detail_card, GContext *ctx, const Layer *layer,
                              int first, int count) {
  const int16_t rect_padding = 22;
  const int16_t rect_height = HEADING_HEIGHT;

  for (int n = 0; n < count; n++) {
    const int i = first + n;
    HealthDetailHeading *heading = &detail_card->headings[i];

    if (!heading->primary_label) {
      continue;
    }

#if PBL_DISPLAY_HEIGHT >= 200
    // Spread the summary content over the taller display instead of packing it at the top
    const int16_t header_y_origin = ((count > 1) ? 40 : 52) + (n * (rect_height + 12));
#else
    const int16_t header_y_origin = ((count > 1) ? 22 : 32) + (n * (rect_height + 5));
#endif

    GRect header_rect = grect_inset(layer->bounds, GEdgeInsets(rect_padding));
    header_rect.origin.y += header_y_origin;
    header_rect.size.h = rect_height;

    prv_draw_heading(detail_card, ctx, heading, &header_rect);
  }
}

static void prv_draw_subtitles(HealthDetailCard *detail_card, GContext *ctx, const Layer *layer) {
  for (int i = 0; i < detail_card->num_subtitles; i++) {
    HealthDetailSubtitle *subtitle = &detail_card->subtitles[i];

    if (!subtitle->label) {
      continue;
    }

    // On taller round displays the subtitle moves down to balance the spread-out headings
    GRect subtitle_rect = layer->bounds;
    subtitle_rect.origin.y += (PBL_DISPLAY_HEIGHT >= 200) ? 170 : 125;
    subtitle_rect.size.h = 36;

    prv_draw_subtitle(detail_card, ctx, subtitle, &subtitle_rect);
  }
}

//! Rows ahead of the headings row, which hold the chart
static int prv_num_chart_rows(const HealthDetailCard *detail_card) {
  return detail_card->chart.draw ? 1 : 0;
}

static void prv_draw_chart(HealthDetailCard *detail_card, GContext *ctx, const Layer *layer) {
  // The chart has a page of its own here, so fill all of it
  graphics_context_set_fill_color(ctx, detail_card->chart.bg_color);
  graphics_fill_rect(ctx, &layer->bounds);
  // Centred, where the display is widest, with the heading above it
  const int16_t inset = 18;
  // Room for the chart's top range label, which rises above it
  const int16_t spacing = 12;
  const int16_t chart_h = detail_card->chart.height;
  const GRect chart_rect = GRect(inset, (layer->bounds.size.h - chart_h) / 2,
                                 layer->bounds.size.w - (2 * inset), chart_h);
  if (prv_num_chart_headings(detail_card) > 0) {
    GRect header_rect = grect_inset(layer->bounds, GEdgeInsets(0, 22));
    header_rect.origin.y = chart_rect.origin.y - spacing - HEADING_HEIGHT;
    header_rect.size.h = HEADING_HEIGHT;
    prv_draw_heading(detail_card, ctx, &detail_card->headings[0], &header_rect);
  }
  detail_card->chart.draw(ctx, &chart_rect, detail_card->chart.context);
}

static void prv_draw_progress_bar(GContext *ctx, HealthProgressBar *progress_bar, GColor bg_color,
                                  GColor fill_color, int current_progress, int typical_progress,
                                  int max_progress) {
  const GColor typical_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack);
  const GColor outline_color = PBL_IF_COLOR_ELSE(GColorClear, GColorBlack);

  health_progress_bar_fill(ctx, progress_bar, bg_color, 0, HEALTH_PROGRESS_BAR_MAX_VALUE);

  if (max_progress > 0) {
    const int current_fill = (current_progress * HEALTH_PROGRESS_BAR_MAX_VALUE) / max_progress;

    health_progress_bar_fill(ctx, progress_bar, fill_color, 0, current_fill);

    if (typical_progress > 0) {
      const int typical_fill = (typical_progress * HEALTH_PROGRESS_BAR_MAX_VALUE) / max_progress;
      health_progress_bar_mark(ctx, progress_bar, typical_color, typical_fill);
    }
  }

  health_progress_bar_outline(ctx, progress_bar, outline_color);
}

static uint16_t prv_get_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index,
                                          void *context) {
  HealthDetailCard *detail_card = (HealthDetailCard *)context;
  return prv_num_chart_rows(detail_card) + detail_card->num_zones + 1;
}

static void prv_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                                  void *context) {
  HealthDetailCard *detail_card = (HealthDetailCard *)context;
  const int num_chart_rows = prv_num_chart_rows(detail_card);

  if (cell_index->row <= num_chart_rows) {
    graphics_context_set_fill_color(ctx, detail_card->bg_color);
    graphics_fill_rect(ctx, &cell_layer->bounds);

    if (cell_index->row < num_chart_rows) {
      prv_draw_chart(detail_card, ctx, cell_layer);
      return;
    }
    const int num_chart_headings = prv_num_chart_headings(detail_card);
    prv_draw_headings(detail_card, ctx, cell_layer, num_chart_headings,
                      detail_card->num_headings - num_chart_headings);
    prv_draw_subtitles(detail_card, ctx, cell_layer);
    return;
  }

  HealthDetailZone *zone = &detail_card->zones[cell_index->row - num_chart_rows - 1];

  char text[48];
  if (zone->value && zone->value[0]) {
    snprintf(text, sizeof(text), "%s %s", zone->label, zone->value);
  } else {
    snprintf(text, sizeof(text), "%s", zone->label);
  }

  const int16_t rect_padding = 5;

  GRect label_rect = grect_inset(cell_layer->bounds, GEdgeInsets(rect_padding));

  if (!menu_layer_is_index_selected(&detail_card->menu_layer, cell_index)) {
#if PBL_DISPLAY_HEIGHT >= 200
    // Multiple unfocused rows are visible per side; center each label in its cell
    label_rect.origin.y = (cell_layer->bounds.size.h - 24) / 2;
#else
    const MenuIndex selected_index = menu_layer_get_selected_index(&detail_card->menu_layer);
    label_rect.origin.y = (cell_index->row < selected_index.row) ? 3 : 22;
#endif

    graphics_context_set_text_color(ctx, gcolor_legible_over(detail_card->bg_color));
    graphics_draw_text(ctx, text, detail_card->subtitle_font, label_rect, GTextOverflowModeWordWrap,
                       GTextAlignmentCenter, nullptr);
  } else {
    const GRect cell_bounds = grect_inset(cell_layer->bounds, GEdgeInsets(0, -1));

    HealthProgressSegment segments[] = {
      {
        // Horizontal bar from left line to right line
        .type = HealthProgressSegmentType_Horizontal,
        .amount_of_total = HEALTH_PROGRESS_BAR_MAX_VALUE,
        .mark_width = 100, // Arbitrarily chosen through trial and error
        .points = {
          {cell_bounds.origin.x, cell_bounds.size.h},
          {cell_bounds.size.w, cell_bounds.size.h},
          {cell_bounds.size.w, cell_bounds.origin.y},
          {cell_bounds.origin.x, cell_bounds.origin.y},
        },
      },
    };

    HealthProgressBar progress_bar = {
      .num_segments = PBL_ARRAY_SIZE(segments),
      .segments = segments,
    };

    prv_draw_progress_bar(ctx, &progress_bar, GColorLightGray, zone->fill_color, zone->progress,
                          detail_card->daily_avg, detail_card->max_progress);

    label_rect.origin.y += 3;

    if (zone->show_crown) {
      const GSize icon_size = gdraw_command_image_get_bounds_size(detail_card->icon_crown);
      GPoint icon_offset = GPoint((cell_layer->bounds.size.w / 2) - (icon_size.w / 2), 4);
      gdraw_command_image_draw(ctx, detail_card->icon_crown, icon_offset);

      label_rect.origin.y += 8;
    }

    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD), label_rect,
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, nullptr);
  }
}

static int16_t prv_get_cell_height_callback(MenuLayer *menu_layer, MenuIndex *cell_index,
                                            void *context) {
  HealthDetailCard *detail_card = (HealthDetailCard *)context;
  if (cell_index->row <= prv_num_chart_rows(detail_card)) {
    return menu_layer_is_index_selected(menu_layer, cell_index) ? PBL_DISPLAY_HEIGHT : 0;
  }

#if PBL_DISPLAY_HEIGHT >= 200
  // Fit three unfocused rows on each side of the focused row
  return menu_layer_is_index_selected(menu_layer, cell_index) ? 50 : 35;
#else
  return menu_layer_is_index_selected(menu_layer, cell_index) ? 50 : 54;
#endif
}

static void prv_refresh_content_indicators(HealthDetailCard *detail_card) {
  const bool is_up_visible = (menu_layer_get_selected_index(&detail_card->menu_layer).row > 0);
  const bool is_down_visible =
      (menu_layer_get_selected_index(&detail_card->menu_layer).row <
       prv_get_num_rows_callback(&detail_card->menu_layer, 0, detail_card) - 1);

  content_indicator_set_content_available(&detail_card->up_indicator, ContentIndicatorDirectionUp,
                                          is_up_visible);

  content_indicator_set_content_available(&detail_card->down_indicator,
                                          ContentIndicatorDirectionDown, is_down_visible);
}

static void prv_selection_changed_callback(struct MenuLayer *menu_layer, MenuIndex new_index,
                                           MenuIndex old_index, void *context) {
  HealthDetailCard *detail_card = (HealthDetailCard *)context;
  prv_refresh_content_indicators(detail_card);
}

static void prv_set_menu_colors(HealthDetailCard *detail_card) {
  menu_layer_set_normal_colors(&detail_card->menu_layer, detail_card->bg_color, GColorWhite);
  menu_layer_set_highlight_colors(&detail_card->menu_layer, detail_card->bg_color, GColorBlack);
}

static void prv_configure_content_indicators(HealthDetailCard *detail_card) {
  ContentIndicatorConfig content_indicator_config = (ContentIndicatorConfig){
    .layer = &detail_card->up_arrow_layer,
    .colors.foreground = gcolor_legible_over(detail_card->bg_color),
    .colors.background = detail_card->bg_color,
  };
  content_indicator_configure_direction(&detail_card->up_indicator, ContentIndicatorDirectionUp,
                                        &content_indicator_config);
  content_indicator_config.layer = &detail_card->down_arrow_layer;
  content_indicator_configure_direction(&detail_card->down_indicator, ContentIndicatorDirectionDown,
                                        &content_indicator_config);
  prv_refresh_content_indicators(detail_card);
}
#endif // PBL_ROUND

static void prv_dark_mode_change_handler(PebbleEvent *event, void *context) {
  HealthDetailCard *detail_card = context;
  detail_card->bg_color = system_theme_get_bg_color();
  window_set_background_color(&detail_card->window, detail_card->bg_color);
#if PBL_ROUND
  prv_set_menu_colors(detail_card);
  prv_configure_content_indicators(detail_card);
#endif
}

HealthDetailCard *health_detail_card_create(const HealthDetailCardConfig *config) {
  HealthDetailCard *detail_card = app_zalloc_check(sizeof(HealthDetailCard));
  window_init(&detail_card->window, WINDOW_NAME("Health Detail Card"));
  health_detail_card_configure(detail_card, config);
  GRect window_frame = detail_card->window.layer.frame;
#if PBL_ROUND
  // setup menu layer
  MenuLayer *menu_layer = &detail_card->menu_layer;
  menu_layer_init(menu_layer, &window_frame);
  menu_layer_set_callbacks(menu_layer, detail_card,
                           &(MenuLayerCallbacks){
                             .get_num_rows = prv_get_num_rows_callback,
                             .get_cell_height = prv_get_cell_height_callback,
                             .draw_row = prv_draw_row_callback,
                             .selection_changed = prv_selection_changed_callback,
                           });
  prv_set_menu_colors(detail_card);
  menu_layer_set_click_config_onto_window(menu_layer, &detail_card->window);
  menu_layer_set_scroll_wrap_around(menu_layer, shell_prefs_get_menu_scroll_wrap_around_enable());
  menu_layer_set_scroll_vibe_on_wrap(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnWrapAround);
  menu_layer_set_scroll_vibe_on_blocked(
      menu_layer, shell_prefs_get_menu_scroll_vibe_behavior() == MenuScrollVibeOnLocked);
  layer_add_child(&detail_card->window.layer, menu_layer_get_layer(menu_layer));

  // setup content indicators
  const int content_indicator_height = 15;
  const GRect down_arrow_layer_frame =
      grect_inset(window_frame, GEdgeInsets(window_frame.size.h - content_indicator_height, 0, 0));
  layer_init(&detail_card->down_arrow_layer, &down_arrow_layer_frame);
  layer_add_child(&detail_card->window.layer, &detail_card->down_arrow_layer);
  content_indicator_init(&detail_card->down_indicator);

  const GRect up_arrow_layer_frame =
      grect_inset(window_frame, GEdgeInsets(0, 0, window_frame.size.h - content_indicator_height));
  layer_init(&detail_card->up_arrow_layer, &up_arrow_layer_frame);
  layer_add_child(&detail_card->window.layer, &detail_card->up_arrow_layer);
  content_indicator_init(&detail_card->up_indicator);

  prv_configure_content_indicators(detail_card);
#else  // PBL_RECT
  // setup scroll layer, which moves a page at a time
  scroll_layer_init(&detail_card->scroll_layer, &window_frame);
  scroll_layer_set_click_config_onto_window(&detail_card->scroll_layer, &detail_card->window);
  scroll_layer_set_context(&detail_card->scroll_layer, detail_card);
  scroll_layer_set_callbacks(&detail_card->scroll_layer,
                             (ScrollLayerCallbacks){
                               .content_offset_changed_handler = prv_content_offset_changed,
                             });
  scroll_layer_set_paging(&detail_card->scroll_layer, true);
  layer_add_child(&detail_card->window.layer, (Layer *)&detail_card->scroll_layer);
  layer_set_update_proc(&detail_card->scroll_layer.content_sublayer,
                        prv_health_detail_scroll_layer_update_proc);

  layer_init(&detail_card->page_dots_layer, &window_frame);
  layer_set_update_proc(&detail_card->page_dots_layer, prv_page_dots_update_proc);
  layer_add_child(&detail_card->window.layer, &detail_card->page_dots_layer);
#endif // PBL_RECT
  detail_card->icon_crown = gdraw_command_image_create_with_resource(RESOURCE_ID_HEALTH_APP_CROWN);
#ifdef HEALTH_DETAIL_TALL_RECT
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
  if (detail_card->dark_mode_event_info.handler) {
    event_service_client_unsubscribe(&detail_card->dark_mode_event_info);
  }
  gdraw_command_image_destroy(detail_card->icon_crown);
#if PBL_ROUND
  menu_layer_deinit(&detail_card->menu_layer);
  content_indicator_deinit(&detail_card->down_indicator);
  content_indicator_deinit(&detail_card->up_indicator);
#else
  layer_deinit(&detail_card->page_dots_layer);
  scroll_layer_deinit(&detail_card->scroll_layer);
#endif
  pbl_i18n_free_all(detail_card);
  app_free(detail_card);
}

void health_detail_card_configure(HealthDetailCard *detail_card,
                                  const HealthDetailCardConfig *config) {
  if (!detail_card || !config) {
    return;
  }
  detail_card->bg_color = config->bg_follows_theme ? system_theme_get_bg_color() : config->bg_color;
  window_set_background_color(&detail_card->window, detail_card->bg_color);
  if (config->bg_follows_theme && !detail_card->dark_mode_event_info.handler) {
    detail_card->dark_mode_event_info = (EventServiceInfo){
      .type = PEBBLE_DARK_MODE_CHANGE_EVENT,
      .handler = prv_dark_mode_change_handler,
      .context = detail_card,
    };
    event_service_client_subscribe(&detail_card->dark_mode_event_info);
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
  if (config->data) {
    detail_card->data = config->data;
  }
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
      .fill_color = is_today ? PBL_IF_ROUND_ELSE(fill_color, today_fill_color) : fill_color,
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
