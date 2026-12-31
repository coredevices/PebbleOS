/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Drawing and keyboard layout adapted from Eric's Pebblegram system app.
#include "chat_view.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/graphics/draw/bitmap.h>
#include <pebble/graphics/draw/gpath.h>
#include <pebble/graphics/ui/action_menu_layer.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/timeline/chat_warp.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

#define BUBBLE_R        12
#define COMPOSE_BAR_H   32
#define CHAT_AVATAR_ARC 170
static GBitmap *s_wallpaper;
#if PBL_COLOR
static GColor s_palette[2];
#endif
typedef struct {
  GColor header, list_bg, list_selected, text, subtext, separator, link, badge;
  GColor chat_bg, in_bubble, out_bubble, bubble_shadow, in_meta, out_meta;
  GColor select_ring, accent, wall_hi;

  GColor on_header, on_selected, on_badge, on_out, on_in, on_accent, on_ring;
} Theme;

static Theme s_theme;

#define TG_HEADER        s_theme.header
#define TG_LIST_BG       s_theme.list_bg
#define TG_LIST_SELECTED s_theme.list_selected
#define TG_TEXT          s_theme.text
#define TG_SUBTEXT       s_theme.subtext
#define TG_SEPARATOR     s_theme.separator
#define TG_LINK          s_theme.link
#define TG_BADGE         s_theme.badge
#define TG_CHAT_BG       s_theme.chat_bg
#define TG_IN_BUBBLE     s_theme.in_bubble
#define TG_OUT_BUBBLE    s_theme.out_bubble
#define TG_BUBBLE_SHADOW s_theme.bubble_shadow
#define TG_IN_META       s_theme.in_meta
#define TG_OUT_META      s_theme.out_meta

#define TG_SELECT_RING s_theme.select_ring
#define TG_ACCENT      s_theme.accent
#define TG_ON_HEADER   s_theme.on_header
#define TG_ON_SELECTED s_theme.on_selected
#define TG_ON_BADGE    s_theme.on_badge
#define TG_ON_OUT      s_theme.on_out
#define TG_ON_IN       s_theme.on_in
#define TG_ON_ACCENT   s_theme.on_accent
#define TG_ON_RING     s_theme.on_ring

static GColor contrast_on(GColor c) {
  return (c.r * 3 + c.g * 6 + c.b) >= 17 ? GColorBlack : GColorWhite;
}

#if PBL_COLOR

static GColor shade(GColor c, int step) {
  GColor out = c;
  out.r = PBL_MAX(0, PBL_MIN(3, c.r + step));
  out.g = PBL_MAX(0, PBL_MIN(3, c.g + step));
  out.b = PBL_MAX(0, PBL_MIN(3, c.b + step));
  return out;
}
#endif

static void theme_apply(void) {
  Theme *t = &s_theme;

  bool dark = system_theme_get_dark_mode();
#if PBL_COLOR
  GColor accent = GColorBlueMoon, bg = dark ? GColorBlack : GColorWhite, out = GColorBlueMoon;
  if (dark) {
    t->header = GColorBlack;
    t->list_bg = GColorBlack;
    t->list_selected = GColorDarkGray;
    t->text = GColorWhite;
    t->subtext = GColorLightGray;
    t->separator = GColorDarkGray;
    t->link = GColorCeleste;
    t->badge = accent;
    t->in_bubble = GColorWhite;
    t->in_meta = GColorDarkGray;
    t->select_ring = GColorVividCerulean;
    t->accent = GColorCobaltBlue;
  } else {
    t->header = accent;
    t->list_bg = GColorWhite;
    t->list_selected = GColorVividCerulean;
    t->text = GColorBlack;
    t->subtext = GColorDarkGray;
    t->separator = GColorLightGray;
    t->link = accent;
    t->badge = accent;
    t->in_meta = GColorDarkGray;
    t->in_bubble = GColorLightGray;
    t->select_ring = GColorBlueMoon;
    t->accent = GColorVividCerulean;
  }
  t->chat_bg = bg;
  t->out_bubble = out;
  t->bubble_shadow = dark ? GColorDarkGray : shade(bg, -1);
  t->wall_hi = dark ? GColorDarkGray : GColorLightGray;
  t->out_meta = GColorCeleste;
#else
  GColor fg = dark ? GColorWhite : GColorBlack;
  GColor bg = dark ? GColorBlack : GColorWhite;
  t->header = t->list_selected = t->text = t->subtext = t->separator = t->link = fg;
  t->badge = t->bubble_shadow = t->in_meta = t->out_meta = fg;
  t->select_ring = t->accent = fg;
  t->list_bg = t->chat_bg = t->in_bubble = t->out_bubble = bg;
#endif
  t->on_header = contrast_on(t->header);
  t->on_selected = contrast_on(t->list_selected);
  t->on_badge = contrast_on(t->badge);
  t->on_out = contrast_on(t->out_bubble);
  t->on_in = contrast_on(t->in_bubble);
  t->on_accent = contrast_on(t->accent);
  t->on_ring = contrast_on(t->select_ring);
}

#if PBL_COLOR
static const uint8_t TG_AVATAR_COLORS[7] = {GColorSunsetOrangeARGB8,   GColorRajahARGB8,
                                            GColorLavenderIndigoARGB8, GColorMayGreenARGB8,
                                            GColorCadetBlueARGB8,      GColorPictonBlueARGB8,
                                            GColorBrilliantRoseARGB8};

#endif
static int round_isqrt(int value) {
  int root = value;
  for (int next = (root + 1) / 2; value > 0 && next < root; next = (root + value / root) / 2) {
    root = next;
  }
  return value > 0 ? root : 0;
}
static void round_span(int y0, int y1, int inset, int *left, int *right) {
  int r = PBL_DISPLAY_WIDTH / 2 - inset;
  int mid = PBL_DISPLAY_HEIGHT / 2;
  int dy = PBL_MAX(PBL_MAX(y0, y1) - mid, mid - PBL_MIN(y0, y1));
  int half = dy < r ? round_isqrt(r * r - dy * dy) : 0;
  *left = PBL_DISPLAY_WIDTH / 2 - half;
  *right = *left + half * 2;
}

static __attribute__((unused)) uint32_t tg_hash(const char *text) {
  uint32_t hash = 5381;
  while (text && *text) {
    hash = ((hash << 5) + hash) + (uint8_t)*text++;
  }
  return hash;
}
static GColor tg_avatar_color(const char *key) {
  return PBL_IF_COLOR_ELSE((GColor){.argb = TG_AVATAR_COLORS[tg_hash(key) % 7]}, GColorBlack);
}
static void mask_avatar_corners(GContext *ctx, GPoint center, int radius, GColor bg_color) {
  graphics_context_set_fill_color(ctx, bg_color);
  for (int y = -radius; y <= radius; y++) {
    int extent = 0;
    while ((extent + 1) * (extent + 1) + y * y <= radius * radius) {
      extent++;
    }
    int corner_w = radius - extent;
    if (corner_w > 0) {
      graphics_fill_round_rect_by_value(ctx, GRect(center.x - radius, center.y + y, corner_w, 1), 0,
                                        GCornerNone);
      graphics_fill_round_rect_by_value(
          ctx, GRect(center.x + extent + 1, center.y + y, corner_w, 1), 0, GCornerNone);
    }
  }
}
static GFont font_bold18(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
}
static GFont font_18(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_18);
}
static GFont font_bold14(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
}
static GFont font_14(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_14);
}

static int text_width(const char *text, GFont font) {
  if (!text || !text[0]) {
    return 0;
  }
  return app_graphics_text_layout_get_content_size(text, font, GRect(0, 0, 400, 40),
                                                   GTextOverflowModeTrailingEllipsis,
                                                   GTextAlignmentLeft)
      .w;
}

static void fill_polygon(GContext *ctx, GPoint *points, int count, GColor color) {
  GPathInfo info = {count, points};
  GPath path;
  gpath_init(&path, &info);
  graphics_context_set_fill_color(ctx, color);
  gpath_draw_filled(ctx, &path);
}

#define NETWORK_ICON_W 12

// A speech bubble for the phone's own messages, with dots for SMS, and otherwise Beeper's "B".
static void draw_network_icon(GContext *ctx, int x, int y, uint8_t icon, GColor mono, bool selected,
                              GColor bg) {
  if (icon) {
    bool sms = icon == 1;
    GColor color =
        selected ? mono : PBL_IF_COLOR_ELSE(sms ? GColorIslamicGreen : GColorBlueMoon, mono);
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_round_rect_by_value(ctx, GRect(x, y + 1, 12, 9), 4, GCornersAll);
    GPoint tail[] = {{x + 1, y + 6}, {x, y + 10}, {x + 5, y + 9}};
    fill_polygon(ctx, tail, PBL_ARRAY_SIZE(tail), color);
    graphics_context_set_fill_color(ctx, bg);
    for (int i = 0; sms && i < 3; i++)
      graphics_fill_round_rect_by_value(ctx, GRect(x + 2 + i * 3, y + 5, 2, 2), 0, GCornerNone);
    return;
  }
#define PT(px, py) GPoint(x + ((px) * 7 + 40) / 80, y + ((py) * 7 + 40) / 80)
  GPoint body[] = {PT(0, 45),   PT(5, 23),   PT(20, 7),    PT(45, 0),    PT(82, 0),
                   PT(107, 7),  PT(122, 23), PT(127, 45),  PT(122, 69),  PT(113, 78),
                   PT(105, 86), PT(120, 98), PT(127, 120), PT(120, 144), PT(104, 157),
                   PT(85, 160), PT(22, 160), PT(22, 84),   PT(9, 72)};
  GPoint hole[] = {PT(16, 45),  PT(20, 29),  PT(30, 20),  PT(45, 18),  PT(82, 18),
                   PT(98, 22),  PT(108, 32), PT(111, 45), PT(108, 58), PT(102, 69),
                   PT(52, 120), PT(60, 78),  PT(45, 78),  PT(30, 73),  PT(20, 63)};
#undef PT
  fill_polygon(ctx, body, PBL_ARRAY_SIZE(body),
               selected ? mono : PBL_IF_COLOR_ELSE(GColorVividViolet, mono));
  fill_polygon(ctx, hole, PBL_ARRAY_SIZE(hole), bg);
}

static void draw_back_chevron(GContext *ctx, GPoint center, GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_line(ctx, GPoint(center.x + 3, center.y - 6), GPoint(center.x - 3, center.y));
  graphics_draw_line(ctx, GPoint(center.x - 3, center.y), GPoint(center.x + 3, center.y + 6));
  graphics_context_set_stroke_width(ctx, 1);
}

static void draw_avatar(GContext *ctx, GPoint center, int radius, const char *title, GBitmap *photo,
                        GColor bg) {
  if (photo) {
    GRect rect = GRect(center.x - radius, center.y - radius, radius * 2, radius * 2);
    if (photo->bounds.size.w == rect.size.w) {
      graphics_draw_bitmap_in_rect(ctx, photo, &rect);
    } else {
      // The header shares the list's cached avatar, including its on-disk resolution.
      for (int y = 0; y < rect.size.h; y++) {
        const uint8_t *row = (const uint8_t *)photo->addr +
                             (y * photo->bounds.size.h / rect.size.h) * photo->row_size_bytes;
        for (int x = 0; x < rect.size.w; x++) {
          int sx = x * photo->bounds.size.w / rect.size.w;
          GColor pixel =
              PBL_IF_COLOR_ELSE((GColor){.argb = row[sx]},
                                (row[sx / 8] & (1u << (sx % 8))) ? GColorWhite : GColorBlack);
          graphics_context_set_stroke_color(ctx, pixel);
          graphics_draw_pixel(ctx, GPoint(rect.origin.x + x, rect.origin.y + y));
        }
      }
    }
    mask_avatar_corners(ctx, center, radius, bg);
    return;
  }

  char initials[9] = {};
  unsigned n = 0;
  for (const char *p = title; *p && n < 5; ++p) {
    if (*p == ' ' || (p != title && p[-1] != ' '))
      continue;
    bool last = n > 0;
    initials[n++] = ((unsigned char)*p < 128) ? toupper((unsigned char)*p) : *p;
    while (((uint8_t)p[1] & 0xc0) == 0x80 && n < 8)
      initials[n++] = *++p;
    if (last)
      break;
  }
  graphics_context_set_fill_color(ctx, tg_avatar_color(title));
  graphics_fill_circle(ctx, center, radius);
  if (!PBL_COLOR) {
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_draw_circle(ctx, center, radius - 1);
  }
  GFont font = radius >= 16 ? font_bold18() : font_bold14();
  int font_h = radius >= 16 ? 18 : 14;
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, initials, font,
                     GRect(center.x - radius, center.y - (font_h / 2) - (radius >= 16 ? 4 : 3),
                           radius * 2, font_h + 4),
                     GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
}

static int draw_badge(GContext *ctx, int right, int center_y, int count, GColor fill, GColor text) {
  graphics_context_set_fill_color(ctx, fill);
  if (count <= 0) {
    graphics_fill_circle(ctx, GPoint(right - 5, center_y), 5);
    return 10;
  }
  char label[8];
  if (count > 999) {
    strcpy(label, "1k+");
  } else {
    snprintf(label, sizeof(label), "%d", count);
  }
  int w = PBL_MAX(20, text_width(label, font_bold14()) + 11);
  GRect pill = GRect(right - w, center_y - 10, w, 20);
  graphics_fill_round_rect_by_value(ctx, pill, 10, GCornersAll);
  graphics_context_set_text_color(ctx, text);
  graphics_draw_text(ctx, label, font_bold14(), GRect(pill.origin.x, pill.origin.y + 1, w, 18),
                     GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
  return w;
}

void chat_view_header(GContext *ctx, const char *title, const char *subtitle, bool chat,
                      GBitmap *photo, int y) {
  GRect b = GRect(0, y, PBL_DISPLAY_WIDTH, HEADER_H);
  graphics_context_set_fill_color(ctx, TG_HEADER);
  graphics_fill_round_rect_by_value(ctx, b, 0, GCornerNone);
  GColor on_header = TG_ON_HEADER;
  GColor sub_color = PBL_IF_COLOR_ELSE(
      gcolor_equal(on_header, GColorWhite) ? GColorCeleste : GColorDarkGray, on_header);
  graphics_context_set_text_color(ctx, on_header);

  if (PBL_ROUND) {
    int left;
    int right;
    round_span(14, 14, 3, &left, &right);
    int avail = right - left;
    bool big = !subtitle && text_width(title, font_bold18()) <= avail;
    GFont font = big ? font_bold18() : font_bold14();
    int title_y = big ? 10 : (subtitle ? 3 : 12);
    int tw = PBL_MIN(avail, text_width(title, font));
    int x = (b.size.w - tw) / 2;
    graphics_draw_text(ctx, title, font, GRect(x, title_y, tw + 2, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
    if (subtitle) {
      round_span(22, 30, 2, &left, &right);
      graphics_context_set_text_color(ctx, sub_color);
      graphics_draw_text(ctx, subtitle, font_14(), GRect(left, title_y + 13, right - left, 16),
                         GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
    }
    return;
  }

  int x = 8;
  int mid = y + b.size.h / 2;
  if (chat) {
    draw_back_chevron(ctx, GPoint(x + 2, mid), on_header);
    x += 12;
    if (b.size.h >= 30) {
      int r = PBL_MIN((b.size.h / 2) - 4, CHAT_AVATAR_R);

      draw_avatar(ctx, GPoint(x + r, mid), r, title, photo, TG_HEADER);
      x += (r * 2) + 7;
    }
  }
  int w = b.size.w - x - 4;
  if (subtitle) {
    graphics_draw_text(ctx, title, font_bold18(), GRect(x, mid - 17, w, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
    graphics_context_set_text_color(ctx, sub_color);
    graphics_draw_text(ctx, subtitle, font_14(), GRect(x, mid - 1, w, 16),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
  } else {
    graphics_draw_text(ctx, title, font_bold18(), GRect(x, mid - 13, w, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
  }
}

void chat_view_row(GContext *ctx, int y, const ChatRow *chat, bool selected, GBitmap *photo) {
  GRect bounds = GRect(0, y, PBL_DISPLAY_WIDTH, CHAT_ROW_H);
  GRect safe = bounds;

  GColor row_bg = selected ? TG_LIST_SELECTED : TG_LIST_BG;
  GColor on_selected = TG_ON_SELECTED;
  GColor title_color = selected ? on_selected : TG_TEXT;
  GColor sub_color = selected ? on_selected : TG_SUBTEXT;

  graphics_context_set_fill_color(ctx, row_bg);
  if (selected)
    graphics_fill_round_rect_by_value(ctx, GRect(0, y + 1, bounds.size.w, bounds.size.h - 2), 0,
                                      GCornerNone);
  int avatar_r = CHAT_AVATAR_R;
  GPoint avatar_c = GPoint(safe.origin.x + avatar_r + 4, y + bounds.size.h / 2);
  int line1_y = y + PBL_IF_ROUND_ELSE(-1, 1);
  int line2_y = line1_y + 21;
  int right = safe.origin.x + safe.size.w - 5;
  int right2 = right;
  if (PBL_ROUND) {
    int left;
    int dy = avatar_c.y - PBL_DISPLAY_HEIGHT / 2;
    dy = PBL_MIN(dy < 0 ? -dy : dy, CHAT_AVATAR_ARC);
    avatar_c.x =
        avatar_r + 5 + CHAT_AVATAR_ARC - round_isqrt(CHAT_AVATAR_ARC * CHAT_AVATAR_ARC - dy * dy);
    round_span(line1_y + 10, line1_y + 10, 6, &left, &right);
    round_span(line2_y + 10, line2_y + 10, 6, &left, &right2);
  }

  draw_avatar(ctx, avatar_c, avatar_r, chat->title, photo, row_bg);
  if (selected && !PBL_COLOR) {
    graphics_context_set_stroke_color(ctx, on_selected);
    graphics_draw_circle(ctx, avatar_c, avatar_r);
  }

  int text_x = avatar_c.x + avatar_r + 7;

  int time_w = chat->time[0] ? text_width(chat->time, font_14()) : 0;

  int meta_w = time_w;
  if (time_w) {
    graphics_context_set_text_color(ctx, sub_color);
    graphics_draw_text(ctx, chat->time, font_14(),
                       GRect(right - time_w - 1, line1_y + 3, time_w + 2, 16),
                       GTextOverflowModeFill, GTextAlignmentRight, nullptr);
  }

  // At the edge of a round screen there can be no room for it.
  if (right - meta_w - NETWORK_ICON_W - 4 >= text_x) {
    meta_w += NETWORK_ICON_W + 4;
    draw_network_icon(ctx, right - meta_w, line1_y + 5, chat->icon,
                      selected ? on_selected : TG_TEXT, selected, row_bg);
  }

  int title_w = PBL_MAX(0, right - text_x - (meta_w ? meta_w + 4 : 0));
  graphics_context_set_text_color(ctx, title_color);
  graphics_draw_text(ctx, chat->title, font_bold18(), GRect(text_x, line1_y - 2, title_w, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);

  int badge_w = 0;
  if (chat->unread) {
    GColor fill = selected ? on_selected : TG_BADGE;
    GColor text = selected ? TG_LIST_SELECTED : TG_ON_BADGE;
    badge_w = draw_badge(ctx, right2, line2_y + 11, chat->unread, fill, text) + 5;
  }
  int preview_x = text_x;
  int preview_w = PBL_MAX(0, right2 - text_x - badge_w);
  const char *preview = chat->preview;
  if ((chat->flags & 1) && chat->sender_len && preview_w > 12) {
    char sender[66];
    size_t len = chat->sender_len + 1;
    memcpy(sender, preview, len);
    sender[len] = '\0';
    int sender_w = PBL_MIN(preview_w / 2, text_width(sender, font_18()));
    graphics_context_set_text_color(ctx, selected ? on_selected : TG_LINK);
    graphics_draw_text(ctx, sender, font_18(), GRect(preview_x, line2_y - 2, sender_w + 2, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
    preview_x += sender_w + 4;
    preview_w -= sender_w + 4;
    preview += len + 1;
  }
  graphics_context_set_text_color(ctx, sub_color);
  graphics_draw_text(ctx, preview, font_18(), GRect(preview_x, line2_y - 2, preview_w, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);

  if (!PBL_ROUND) {
    int divider_x = text_x;
    GColor divider_color = TG_SEPARATOR;
    const int divider_y = y + bounds.size.h - 1;
    graphics_context_set_stroke_color(ctx, divider_color);
    graphics_draw_line(ctx, GPoint(divider_x, divider_y), GPoint(bounds.size.w, divider_y));
  }
}
static void draw_bubble_shape(GContext *ctx, GRect r, GColor fill) {
  int radius = PBL_MIN(BUBBLE_R, r.size.h / 2);
  graphics_context_set_fill_color(ctx, fill);
#if PBL_ROUND
  // The round display renders into rectangular strips before scaling.
  for (int y = PBL_MAX(0, -r.origin.y); y < PBL_MIN(r.size.h, CHAT_WARP_STRIP_ROWS - r.origin.y);
       y++) {
    int edge = PBL_MIN(y, r.size.h - y - 1);
    int d = PBL_MAX(0, radius - edge - 1);
    int cut = radius - round_isqrt(radius * radius - d * d);
    graphics_fill_round_rect_by_value(
        ctx, GRect(r.origin.x + cut, r.origin.y + y, r.size.w - 2 * cut, 1), 0, GCornerNone);
  }
#else
  graphics_fill_round_rect_by_value(ctx, r, radius, GCornersAll);
#endif
}
void chat_view_network(uint8_t icon) {
#if PBL_COLOR
  s_theme.out_bubble = icon == 1 ? GColorIslamicGreen : GColorBlueMoon;
  s_theme.on_out = GColorWhite;
#endif
}
GColor chat_view_bg(void) {
  return TG_CHAT_BG;
}
void chat_view_sender(GContext *ctx, GPoint center, const char *sender) {
  draw_avatar(ctx, center, 11, sender, nullptr, TG_CHAT_BG);
}
int chat_view_name_width(const char *text) {
  return text_width(text, font_bold14());
}
void chat_view_pill(GContext *ctx, int y, const char *text) {
  int w = PBL_MIN(PBL_DISPLAY_WIDTH - 10, chat_view_name_width(text) + 20);
  GRect box = GRect((PBL_DISPLAY_WIDTH - w) / 2, y, w, 22);
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorLightGray, TG_TEXT));
  graphics_fill_round_rect_by_value(ctx, box, 11, GCornersAll);
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorBlack, TG_LIST_BG));
  graphics_draw_text(ctx, text, font_bold14(), box, GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, nullptr);
}
void chat_view_bubble(GContext *ctx, GRect r, bool outgoing, bool selected) {
#if PBL_COLOR
  if (selected) {
    draw_bubble_shape(ctx, GRect(r.origin.x - 2, r.origin.y - 2, r.size.w + 4, r.size.h + 4),
                      TG_SELECT_RING);
  }
  GColor out = TG_OUT_BUBBLE;
  draw_bubble_shape(ctx, r, outgoing ? out : TG_IN_BUBBLE);
#else
  draw_bubble_shape(ctx, r, TG_IN_BUBBLE);
  graphics_context_set_stroke_color(ctx, TG_TEXT);
  graphics_draw_round_rect_by_value(ctx, r, BUBBLE_R);
  if (selected) {
    graphics_draw_round_rect_by_value(
        ctx, GRect(r.origin.x + 1, r.origin.y + 1, r.size.w - 2, r.size.h - 2), BUBBLE_R - 1);
    graphics_draw_round_rect_by_value(
        ctx, GRect(r.origin.x + 2, r.origin.y + 2, r.size.w - 4, r.size.h - 4), BUBBLE_R - 2);
  }
#endif
}
// A bubble for a screen that isn't warped.
void chat_view_tile(GContext *ctx, GRect r, bool selected) {
#if PBL_ROUND
  int radius = PBL_MIN(BUBBLE_R, r.size.h / 2);
  if (selected) {
    graphics_context_set_fill_color(ctx, TG_SELECT_RING);
    graphics_fill_round_rect_by_value(
        ctx, GRect(r.origin.x - 2, r.origin.y - 2, r.size.w + 4, r.size.h + 4), radius + 2,
        GCornersAll);
  }
  graphics_context_set_fill_color(ctx, TG_IN_BUBBLE);
  graphics_fill_round_rect_by_value(ctx, r, radius, GCornersAll);
#else
  chat_view_bubble(ctx, r, false, selected);
#endif
}
static void draw_mic_icon(GContext *ctx, GPoint c, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  graphics_fill_round_rect_by_value(ctx, GRect(c.x - 3, c.y - 8, 7, 11), 3, GCornersAll);
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, GPoint(c.x - 6, c.y - 1), GPoint(c.x - 6, c.y + 1));
  graphics_draw_line(ctx, GPoint(c.x + 6, c.y - 1), GPoint(c.x + 6, c.y + 1));
  graphics_draw_line(ctx, GPoint(c.x - 5, c.y + 3), GPoint(c.x - 2, c.y + 6));
  graphics_draw_line(ctx, GPoint(c.x + 5, c.y + 3), GPoint(c.x + 2, c.y + 6));
  graphics_draw_line(ctx, GPoint(c.x, c.y + 6), GPoint(c.x, c.y + 9));
  graphics_context_set_stroke_width(ctx, 1);
}

static void draw_send_icon(GContext *ctx, GPoint c, GColor color) {
  GPoint points[] = {{c.x - 6, c.y - 7}, {c.x + 8, c.y}, {c.x - 6, c.y + 7}, {c.x - 3, c.y}};
  GPathInfo info = {.num_points = 4, .points = points};
  GPath path;
  gpath_init(&path, &info);
  graphics_context_set_fill_color(ctx, color);
  gpath_draw_filled(ctx, &path);
}

static uint8_t system_text_size(void) {
  PreferredContentSize size = alerts_preferences_get_notification_content_size();
  if (size == NotificationContentSizeSystem) {
    size = system_theme_get_content_size();
  }
  switch (size) {
    case PreferredContentSizeSmall:
      return 1;
    case PreferredContentSizeMedium:
      return 2;
    case PreferredContentSizeLarge:
      return 3;
    default:
#ifdef CONFIG_PLATFORM_BLINIX
      return 4;
#else
      return 3;
#endif
  }
}

static uint8_t s_size;
static GFont message_font(void) {
  static const char *const keys[] = {
    FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_18, FONT_KEY_GOTHIC_24_BOLD, FONT_KEY_GOTHIC_28,
    FONT_KEY_GOTHIC_36
  };
  return fonts_get_system_font(keys[s_size]);
}
int chat_view_draft_height(const char *draft) {
  if (!*draft)
    return 32;
  int fh = fonts_get_font_height(message_font());
  int max_h = PBL_MAX(1, PBL_MIN(4, PBL_DISPLAY_HEIGHT / 2 / fh)) * fh;
  return PBL_MAX(
      32,
      PBL_MIN(chat_view_height(draft, PBL_IF_ROUND_ELSE(140, PBL_DISPLAY_WIDTH - 12) - 56), max_h) +
          12);
}
static GRect compose_mic_rect(GRect compose) {
  return GRect(compose.origin.x + compose.size.w - COMPOSE_BAR_H,
               compose.origin.y + compose.size.h - COMPOSE_BAR_H, COMPOSE_BAR_H, COMPOSE_BAR_H);
}

void chat_view_compose(GContext *ctx, GRect compose, const char *draft, bool selected,
                       bool resume) {
  GRect mic = compose_mic_rect(compose);
  GRect field =
      GRect(compose.origin.x, compose.origin.y, compose.size.w - mic.size.w - 4, compose.size.h);
  int r = COMPOSE_BAR_H / 2;
#if PBL_COLOR
  graphics_context_set_fill_color(ctx, TG_BUBBLE_SHADOW);
  graphics_fill_round_rect_by_value(
      ctx, GRect(field.origin.x, field.origin.y + 1, field.size.w, field.size.h), r, GCornersAll);
#endif
  graphics_context_set_fill_color(ctx, TG_IN_BUBBLE);
  graphics_fill_round_rect_by_value(ctx, field, r, GCornersAll);
  if (selected || !PBL_COLOR) {
    graphics_context_set_stroke_color(ctx, selected ? TG_SELECT_RING : TG_TEXT);
    graphics_context_set_stroke_width(ctx, selected ? 2 : 1);
    graphics_draw_round_rect_by_value(ctx, field, r);
    graphics_context_set_stroke_width(ctx, 1);
  }

  graphics_context_set_text_color(ctx, *draft || resume ? TG_ON_IN : TG_IN_META);
  if (*draft) {
    graphics_draw_text(ctx, draft, message_font(),
                       GRect(field.origin.x + 12, field.origin.y + 4 - s_size, field.size.w - 20,
                             field.size.h - 6),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
  } else {
    graphics_draw_text(
        ctx, resume ? pbl_i18n_get("Continue draft", &s_theme) : pbl_i18n_get("Message", &s_theme),
        font_18(), GRect(field.origin.x + 12, field.origin.y + 4, field.size.w - 16, 22),
        GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, nullptr);
  }
  GPoint mc = GPoint(mic.origin.x + mic.size.w / 2, mic.origin.y + mic.size.h / 2);
#if PBL_COLOR
  graphics_context_set_fill_color(ctx, TG_BUBBLE_SHADOW);
  graphics_fill_circle(ctx, GPoint(mc.x, mc.y + 1), r);
#endif
  graphics_context_set_fill_color(ctx, selected ? TG_SELECT_RING : TG_ACCENT);
  graphics_fill_circle(ctx, mc, r);
  if (*draft) {
    draw_send_icon(ctx, mc, selected ? TG_ON_RING : TG_ON_ACCENT);
  } else {
    draw_mic_icon(ctx, mc, selected ? TG_ON_RING : TG_ON_ACCENT);
  }
}

#ifdef CONFIG_TOUCH
static const char *const KB_ALPHA[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
static const char *const KB_SYMBOLS[3] = {"1234567890", "-/:;()$&@", ".,?!'\"+"};
static const char *const KB_SYMBOLS_2[3] = {"[]{}#%^*+=", "_\\|~<>`;:", ".,?!'\"@"};

static void kb_key_units(int row, int index, int *start, int *count) {
  if (row == 0) {
    *start = index * 2;
    *count = 2;
  } else if (row == 1) {
    *start = 1 + index * 2;
    *count = 2;
  } else if (row == 2) {
    if (index == 0) {
      *start = 0;
      *count = 3;
    } else if (index == 8) {
      *start = 17;
      *count = 3;
    } else {
      *start = 3 + (index - 1) * 2;
      *count = 2;
    }
  } else {
    // Give the ABC key room on the narrower bottom row of a round display.
    enum {
      ModeWidth = PBL_IF_ROUND_ELSE(5, 4)
    };
    static const int edges[] = {0, ModeWidth, ModeWidth + 2, 14, 16, 20};
    *start = edges[index];
    *count = edges[index + 1] - *start;
  }
}

int kb_row_key_count(int row) {
  return row == 0 ? 10 : row == 1 ? 9 : row == 2 ? 9 : 5;
}

#define KB_ROW_H PBL_IF_ROUND_ELSE(24, 22)
#define KB_UNITS 20
void chat_view_key(GContext *ctx, GRect box, const char *key, bool special, bool accent) {
  graphics_context_set_fill_color(ctx, accent    ? GColorCobaltBlue
                                       : special ? GColorLightGray
                                                 : GColorWhite);
  graphics_fill_round_rect_by_value(ctx, box, 4, GCornersAll);
  GColor fg = accent ? GColorWhite : GColorBlack;
  if (special && *key == '^') {
    GPoint c = GPoint(box.origin.x + box.size.w / 2, box.origin.y + box.size.h / 2);
    GPoint pts[] = {{-8, 0}, {0, -8}, {8, 0}, {4, 0}, {4, 7}, {-4, 7}, {-4, 0}};
    for (unsigned i = 0; i < PBL_ARRAY_SIZE(pts); i++) {
      pts[i].x += c.x;
      pts[i].y += c.y;
    }
    fill_polygon(ctx, pts, PBL_ARRAY_SIZE(pts), fg);
    return;
  }
  bool small = strlen(key) > 1 || *key == ' ';
  if (*key == ' ')
    key = pbl_i18n_get("space", &s_theme);
  graphics_context_set_text_color(ctx, fg);
  box.origin.y += (box.size.h - (small ? 18 : 22)) / 2;
  graphics_draw_text(ctx, key, small ? font_bold14() : font_bold18(), box, GTextOverflowModeFill,
                     GTextAlignmentCenter, nullptr);
}
// The key under the finger, above it.
void chat_view_key_preview(GContext *ctx, GRect key, char ch) {
  enum {
    W = 36,
    H = 40
  };
  int center = key.origin.x + key.size.w / 2;
  int y = PBL_MAX(2, key.origin.y - 48 - H), left = 2, right = PBL_DISPLAY_WIDTH - 2;
  if (PBL_ROUND)
    round_span(y, y + H, 2, &left, &right);
  GRect head = GRect(PBL_MAX(left, PBL_MIN(right - W, center - W / 2)), y, W, H);
  int tip = PBL_MAX(head.origin.x + 8, PBL_MIN(head.origin.x + W - 8, center));
  GPoint outline[] = {{tip - 12, y + H - 2}, {tip + 12, y + H - 2}, {tip, y + H + 15}};
  GPoint tail[] = {{tip - 9, y + H - 2}, {tip + 9, y + H - 2}, {tip, y + H + 11}};
  graphics_context_set_fill_color(ctx, GColorDarkGray);
  graphics_fill_round_rect_by_value(ctx, grect_inset(head, GEdgeInsets(-2)), 8, GCornersAll);
  fill_polygon(ctx, outline, PBL_ARRAY_SIZE(outline), GColorDarkGray);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_round_rect_by_value(ctx, head, 6, GCornersAll);
  fill_polygon(ctx, tail, PBL_ARRAY_SIZE(tail), GColorWhite);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, (char[]){ch, 0}, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD), head,
                     GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
}
// Thicker towards the finger.
void chat_view_trail(GContext *ctx, const GPoint *points, int count) {
  for (int i = 1; i < count; i++) {
    graphics_context_set_stroke_color(ctx, GColorCobaltBlue);
    graphics_context_set_stroke_width(ctx, 2 + i * 3 / count);
    graphics_draw_line(ctx, points[i - 1], points[i]);
  }
  graphics_context_set_stroke_width(ctx, 1);
}
void chat_view_input(GContext *ctx, int top, const char *text) {
  graphics_context_set_fill_color(ctx, GColorDarkGray);
  graphics_fill_round_rect_by_value(
      ctx, GRect(0, top - 52, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT - top + 52), 0, GCornerNone);
  int pad = PBL_IF_ROUND_ELSE(13, 6);
  GRect input = GRect(pad, top - 49, PBL_DISPLAY_WIDTH - 2 * pad, 24);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_round_rect_by_value(ctx, input, 12, GCornersAll);
  graphics_context_set_stroke_color(ctx, GColorCobaltBlue);
  graphics_draw_round_rect_by_value(ctx, input, 12);
  graphics_context_set_text_color(ctx, *text ? GColorBlack : GColorDarkGray);
  int x = pad + 8, y = input.origin.y + 1;
  graphics_draw_text(ctx, *text ? text : pbl_i18n_get("Message...", &s_theme), font_18(),
                     GRect(x, y, input.size.w - 14, 22), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, nullptr);
  if (*text) {
    x += text_width(text, font_18()) + 1;
    graphics_draw_line(ctx, GPoint(x, y + 3), GPoint(x, y + 19));
  }
}
GRect chat_key_rect(int row, int index) {
  int top = PBL_DISPLAY_HEIGHT - (4 - row) * KB_ROW_H - PBL_IF_ROUND_ELSE(25, 3);
  int x = 2, w = PBL_DISPLAY_WIDTH - 4;
  int start, count;
  if (PBL_ROUND) {
    int right;

    round_span(top, top + KB_ROW_H, 2, &x, &right);
    w = right - x;
  }
  kb_key_units(row, index, &start, &count);
  int left = x + (w * start) / KB_UNITS;
  int right = x + (w * (start + count)) / KB_UNITS;
  return GRect(left + 1, top + 1, PBL_MAX(1, right - left - 2), KB_ROW_H - 2);
}

const char *chat_key(int row, int index, bool symbols, bool shift, char label[2]) {
  if (row == 3) {
    if (index == 0)
      return symbols ? "ABC" : "123";
    if (index == 4)
      return pbl_i18n_get("send", &s_theme);
    return index == 2 ? " " : index == 1 ? "," : ".";
  }
  if (row == 2 && !index)
    return symbols ? (shift ? "123" : "#+=") : "^";
  if (row == 2 && index == 8)
    return "del";
  const char *const *rows = symbols ? (shift ? KB_SYMBOLS_2 : KB_SYMBOLS) : KB_ALPHA;
  char ch = rows[row][index - (row == 2)];
  label[0] = shift ? toupper(ch) : ch;
  label[1] = 0;
  return label;
}
#endif

void chat_view_wallpaper(unsigned index) {
#if PBL_COLOR
  static const uint32_t resources[] = {
    0,
    RESOURCE_ID_CHAT_WALLPAPER,
    RESOURCE_ID_CHAT_WALLPAPER_SPACE,
    RESOURCE_ID_CHAT_WALLPAPER_PETS,
    RESOURCE_ID_CHAT_WALLPAPER_FOOD,
    RESOURCE_ID_CHAT_WALLPAPER_TRAVEL,
    RESOURCE_ID_CHAT_WALLPAPER_PARTY,
  };
  gbitmap_destroy(s_wallpaper);
  uint32_t resource = resources[index % PBL_ARRAY_SIZE(resources)];
  s_wallpaper = resource ? gbitmap_create_with_resource(resource) : nullptr;
  if (s_wallpaper)
    gbitmap_set_palette(s_wallpaper, s_palette, false);
#endif
}

void chat_view_init(void) {
  theme_apply();
  s_size = system_text_size();
#if PBL_COLOR
  s_palette[0] = s_theme.chat_bg;
  s_palette[1] = s_theme.wall_hi;
  chat_view_wallpaper(0);
#endif
}
void chat_view_deinit(void) {
  gbitmap_destroy(s_wallpaper);
  s_wallpaper = nullptr;
  pbl_i18n_free_all(&s_theme);
}
void chat_view_background(GContext *ctx, GRect bounds, bool thread) {
  if (thread && s_wallpaper)
    graphics_draw_bitmap_in_rect(ctx, s_wallpaper, &bounds);
  else {
    graphics_context_set_fill_color(ctx, thread ? TG_CHAT_BG : TG_LIST_BG);
    graphics_fill_round_rect_by_value(ctx, bounds, 0, GCornerNone);
  }
}
void chat_view_emoji(GContext *ctx, GRect box, const char *glyph, bool selected, uint8_t *pixels) {
  if (selected) {
    GRect face = grect_inset(box, GEdgeInsets(3));
    graphics_context_set_fill_color(ctx, GColorDarkGray);
    graphics_fill_round_rect_by_value(ctx, face, 8, GCornersAll);
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_draw_round_rect_by_value(ctx, face, 8);
  }
  GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
  if (pixels)
    action_menu_draw_scaled_glyph(ctx, glyph, font, &box, pixels, GColorWhite);
  else {
    graphics_context_set_text_color(ctx, GColorWhite);
    box.origin.y += (box.size.h - 34) / 2;
    graphics_draw_text(ctx, glyph, font, box, GTextOverflowModeFill, GTextAlignmentCenter, nullptr);
  }
}
void chat_view_hint(GContext *ctx, GRect box, const char *text) {
  graphics_context_set_text_color(ctx, TG_TEXT);
  graphics_draw_text(ctx, text, font_bold18(), box, GTextOverflowModeWordWrap, GTextAlignmentCenter,
                     nullptr);
}

void chat_view_text(GContext *ctx, GRect box, const char *text, bool outgoing, bool meta) {
  graphics_context_set_text_color(ctx, outgoing ? TG_ON_OUT : TG_ON_IN);
  box.origin.y -= meta ? 2 : 2 + s_size;
  box.size.h += 8;
  graphics_draw_text(ctx, text, meta ? font_bold14() : message_font(), box,
                     meta ? GTextOverflowModeTrailingEllipsis : GTextOverflowModeWordWrap,
                     GTextAlignmentLeft, nullptr);
}
void chat_view_quote(GContext *ctx, GRect box, const char *text, bool outgoing) {
  graphics_context_set_fill_color(ctx, outgoing ? TG_ON_OUT : TG_ON_IN);
  graphics_fill_round_rect_by_value(ctx, GRect(box.origin.x, box.origin.y + 1, 2, 13), 0,
                                    GCornerNone);
  chat_view_text(ctx, GRect(box.origin.x + 6, box.origin.y, box.size.w - 6, box.size.h), text,
                 outgoing, true);
}
void chat_view_full(GContext *ctx, const char *heading, const char *when, const char *text,
                    int height, int offset) {
  GRect bounds = GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  int pad = FULL_PAD, header_h = FULL_HEADER_H, top = -offset, text_w = bounds.size.w - 2 * pad;
  GFont full_font = message_font();
  GSize text_size = GSize(text_w, height);
  int total = header_h + height + 24 + PBL_IF_ROUND_ELSE(30, 0);
  int max_scroll = total - bounds.size.h + 8;
  graphics_context_set_text_color(ctx, TG_TEXT);
  graphics_draw_text(ctx, text, full_font, GRect(pad, top + header_h + 4, text_w, text_size.h + 8),
                     GTextOverflowModeWordWrap, GTextAlignmentLeft, nullptr);

  // Header scrolls away with the text, like a message card.
  graphics_context_set_fill_color(ctx, TG_HEADER);
  graphics_fill_round_rect_by_value(ctx, GRect(0, top, bounds.size.w, header_h), 0, GCornerNone);
  if (heading && heading[0]) {
    int avatar_r = 10;
    if (!PBL_ROUND) {
      draw_avatar(ctx, GPoint(pad + avatar_r, top + header_h / 2), avatar_r, heading, nullptr,
                  TG_HEADER);
    }
    int name_y = top + (PBL_ROUND ? 22 : 3);
    int name_x = pad + (PBL_ROUND ? 0 : avatar_r * 2 + 6);
    graphics_context_set_text_color(ctx, TG_ON_HEADER);
    graphics_draw_text(ctx, heading, font_bold18(),
                       GRect(name_x, name_y, bounds.size.w - name_x - pad, 22),
                       GTextOverflowModeTrailingEllipsis,
                       PBL_ROUND ? GTextAlignmentCenter : GTextAlignmentLeft, nullptr);
    if (when[0]) {
      graphics_context_set_text_color(
          ctx, PBL_IF_COLOR_ELSE(
                   gcolor_equal(TG_ON_HEADER, GColorWhite) ? GColorCeleste : GColorDarkGray,
                   TG_ON_HEADER));
      graphics_draw_text(ctx, when, font_14(),
                         GRect(name_x, name_y + 20, bounds.size.w - name_x - pad, 16),
                         GTextOverflowModeTrailingEllipsis,
                         PBL_ROUND ? GTextAlignmentCenter : GTextAlignmentLeft, nullptr);
    }
  }

  // Slim scroll indicator.
  if (max_scroll > 0 && !PBL_ROUND) {
    int track_h = bounds.size.h - 8;
    int thumb_h = PBL_MAX(16, (track_h * bounds.size.h) / total);
    int thumb_y = 4 + ((track_h - thumb_h) * offset) / max_scroll;
    graphics_context_set_fill_color(ctx, TG_SEPARATOR);
    graphics_fill_round_rect_by_value(ctx, GRect(bounds.size.w - 4, thumb_y, 3, thumb_h), 1,
                                      GCornersAll);
  }
}

int chat_view_height(const char *text, int width) {
  return app_graphics_text_layout_get_content_size(text, message_font(), GRect(0, 0, width, 6000),
                                                   GTextOverflowModeWordWrap, GTextAlignmentLeft)
      .h;
}

int chat_view_width(const char *text, int max_width) {
  return app_graphics_text_layout_get_content_size(text, message_font(),
                                                   GRect(0, 0, max_width, 6000),
                                                   GTextOverflowModeWordWrap, GTextAlignmentLeft)
      .w;
}

void chat_view_favourite(GContext *ctx, GPoint c, int pitch, const char *name, GBitmap *photo,
                         bool selected) {
  if (selected) {
    graphics_context_set_fill_color(ctx, TG_LIST_SELECTED);
    graphics_fill_circle(ctx, c, CHAT_AVATAR_R + 3);
  }
  draw_avatar(ctx, c, CHAT_AVATAR_R, name, photo, selected ? TG_LIST_SELECTED : TG_LIST_BG);
  graphics_context_set_text_color(ctx, selected ? TG_LINK : TG_TEXT);
  graphics_draw_text(ctx, name, font_14(),
                     GRect(c.x - pitch / 2 + 1, c.y + CHAT_AVATAR_R + 1, pitch - 2, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
}
