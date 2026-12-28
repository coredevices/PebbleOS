/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/platform.h>
#include <pebble/services/chat.h>
#include <pebble/ui/ui.h>

#define HEADER_H      PBL_IF_ROUND_ELSE(34, PBL_DISPLAY_WIDTH <= 160 ? 26 : 32)
#define CHAT_AVATAR_R PBL_IF_ROUND_ELSE(16, PBL_DISPLAY_WIDTH <= 160 ? 15 : 19)
#define CHAT_ROW_H    PBL_IF_ROUND_ELSE(46, PBL_DISPLAY_WIDTH <= 160 ? 44 : 48)
#define FULL_HEADER_H PBL_IF_ROUND_ELSE(66, 46)
#define FULL_PAD      PBL_IF_ROUND_ELSE(30, 10)

typedef struct {
  Uuid id, contact;
  uint32_t hash;
  bool has_contact, has_avatar, favourite;
  uint16_t unread;
  uint8_t flags, icon, sender_len, actions;
  char title[65], preview[97], time[10];
} ChatRow;

void chat_view_init(void);
void chat_view_wallpaper(unsigned index);
void chat_view_favourite(GContext *ctx, GPoint c, int pitch, const char *name, GBitmap *photo,
                         bool selected);
int chat_view_width(const char *text, int max_width);
void chat_view_deinit(void);
void chat_view_background(GContext *ctx, GRect bounds, bool thread);
void chat_view_row(GContext *ctx, int y, const ChatRow *chat, bool selected, GBitmap *photo);
void chat_view_header(GContext *ctx, const char *title, const char *subtitle, bool chat,
                      GBitmap *photo, int y);
void chat_view_bubble(GContext *ctx, GRect rect, bool outgoing, bool selected);
void chat_view_tile(GContext *ctx, GRect rect, bool selected);
void chat_view_compose(GContext *ctx, GRect rect, const char *draft, bool selected, bool resume);
void chat_view_emoji(GContext *ctx, GRect box, const char *glyph, bool selected, uint8_t *pixels);
void chat_view_hint(GContext *ctx, GRect box, const char *text);
void chat_view_text(GContext *ctx, GRect box, const char *text, bool outgoing, bool meta);
void chat_view_quote(GContext *ctx, GRect box, const char *text, bool outgoing);
void chat_view_full(GContext *ctx, const char *heading, const char *when, const char *text,
                    int height, int offset);
void chat_view_sender(GContext *ctx, GPoint center, const char *sender);
void chat_view_pill(GContext *ctx, int y, const char *text);
void chat_view_network(uint8_t icon);
int chat_view_name_width(const char *text);
int chat_view_draft_height(const char *draft);
GColor chat_view_bg(void);
int chat_view_height(const char *text, int width);
#ifdef CONFIG_TOUCH
void chat_view_key(GContext *ctx, GRect box, const char *key, bool special, bool accent);
void chat_view_key_preview(GContext *ctx, GRect key, char ch);
void chat_view_trail(GContext *ctx, const GPoint *points, int count);
void chat_view_input(GContext *ctx, int top, const char *text);
GRect chat_key_rect(int row, int index);
int kb_row_key_count(int row);
const char *chat_key(int row, int index, bool symbols, bool shift, char label[2]);
#endif
