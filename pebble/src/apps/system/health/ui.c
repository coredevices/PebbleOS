/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "ui.h"

#include <time.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/util/string.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/applib/pbl_std/pbl_std.h>
#include <pebble/applib/platform.h>
#include <pebble/services/clock.h>
#include <pebble/services/time.h>

#define HEALTH_INSET (18 + HEALTH_X_OFFSET / 5)

// Draws the rounded pill background and the "TYPICAL <day>" header, common to
// both the single-value and split layouts. Returns the pill rect with origin.y
// already nudged up to compensate for the text renderer's top padding, so
// callers can position their body rows relative to it.
static GRect prv_render_typical_pill(GContext *ctx, Layer *layer, int pill_height) {
  time_t now = pbl_realtime();
  struct pbl_tm time_tm;
  pbl_localtime_r(&now, &time_tm);
  char weekday[8];
  pbl_strftime_r(weekday, sizeof(weekday), "%a", &time_tm);
  toupper_str(weekday);

  char typical_text[32];
  snprintf(typical_text, sizeof(typical_text), pbl_i18n_get("TYPICAL %s", layer), weekday);

  // Push the pill lower by a third of the display's vertical health-offset.
  // Scales to the slack available — zero on legacy-sized displays (asterix,
  // flint), a few px on taller displays (obelix, getafix). Applies to both
  // activity and sleep cards on those taller displays; the extra breathing
  // room reads better on both.
  const int y =
      PBL_IF_RECT_ELSE(PBL_IF_BW_ELSE(122, 120), 125) + HEALTH_Y_OFFSET + HEALTH_Y_OFFSET / 3;
  GRect rect = GRect(0, y, layer->bounds.size.w, pill_height);
#if PBL_RECT
  rect = grect_inset(rect, GEdgeInsets(0, HEALTH_INSET));
#endif

  const GColor bg_color = PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack);
  const GColor text_color = PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite);
  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);

  graphics_context_set_fill_color(ctx, bg_color);
  graphics_fill_round_rect(ctx, &rect, 3, GCornersAll);

  // Compensate for the text renderer's top padding so the header glyphs sit
  // just inside the pill's visual top edge.
  rect.origin.y -= PBL_IF_RECT_ELSE(3, 2);

  graphics_context_set_text_color(ctx, text_color);

  // Row 1: TYPICAL <day>, full width.
  GRect header_rect = rect;
  header_rect.size.h = 16;
  graphics_draw_text(ctx, typical_text, font, header_rect, GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, nullptr);

  return rect;
}

void health_ui_render_typical_text_box(GContext *ctx, Layer *layer, const char *value_text) {
  GRect rect = prv_render_typical_pill(ctx, layer, PBL_IF_RECT_ELSE(35, 36));

  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);

  // Row 2: the single value line, full width below the header.
  GRect value_rect = rect;
  value_rect.size.h = 16;
  value_rect.origin.y += 16;
  graphics_draw_text(ctx, value_text, font, value_rect, GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, nullptr);
}

void health_ui_render_split_typical_text_box(GContext *ctx, Layer *layer, const char *left_value,
                                             const char *left_label, const char *right_value,
                                             const char *right_label) {
  GRect rect = prv_render_typical_pill(ctx, layer, 53);

  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  const GFont small_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

  // On round we narrow the column band so the two halves sit closer to the
  // pill's center instead of marooned at the round display's edges.
  const int16_t col_band_inset = PBL_IF_RECT_ELSE(0, 40);
  const int16_t col_w = (rect.size.w - 2 * col_band_inset) / 2;

  // Row 2: values, numbers on top.
  GRect val_left = GRect(rect.origin.x + col_band_inset, rect.origin.y + 18, col_w, 16);
  GRect val_right = val_left;
  val_right.origin.x += val_left.size.w;
  graphics_draw_text(ctx, left_value, font, val_left, GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, nullptr);
  graphics_draw_text(ctx, right_value, font, val_right, GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, nullptr);

  // Row 3: labels below the numbers, in black.
  const GColor label_color = GColorArmyGreen;
  GRect sub_left = val_left;
  sub_left.origin.y += 18;
  sub_left.size.h = 14;
  GRect sub_right = sub_left;
  sub_right.origin.x += sub_left.size.w;
  graphics_context_set_text_color(ctx, label_color);
  graphics_draw_text(ctx, left_label, small_font, sub_left, GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, nullptr);
  graphics_draw_text(ctx, right_label, small_font, sub_right, GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, nullptr);

  // Vertical divider between the two columns, 1px wide black.
  graphics_context_set_stroke_color(ctx, label_color);
  graphics_context_set_stroke_width(ctx, 1);
  const int16_t divider_x = rect.origin.x + rect.size.w / 2;
  graphics_draw_line(ctx, GPoint(divider_x, val_left.origin.y + 6),
                     GPoint(divider_x, sub_left.origin.y + sub_left.size.h));
}
