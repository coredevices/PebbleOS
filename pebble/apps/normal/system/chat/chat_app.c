/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "chat_app.h"

#include "../send_text/send_text.h"
#include "chat_images.h"
#include "chat_typing.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/applib/pbl_std/pbl_std.h>
#include <pebble/applib/touch_service.h>
#include <pebble/applib/ui/action_menu_window.h>
#include <pebble/applib/voice/dictation_session.h>
#include <pebble/graphics/ui/action_menu_hierarchy.h>
#include <pebble/graphics/ui/action_menu_layer.h>
#include <pebble/services/blob_db/chat_db.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/blob_db/watch_app_prefs_db.h>
#include <pebble/services/clock.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/contacts/contacts.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/timeline/chat_warp.h>
#include <pebble/services/timeline/item.h>
#include <pebble/ui/app_window_stack.h>

#define WIDTH  PBL_DISPLAY_WIDTH
#define HEIGHT PBL_DISPLAY_HEIGHT
#define SIDE   PBL_IF_ROUND_ELSE(30, 10)
#define BOTTOM PBL_IF_ROUND_ELSE(28, 5)
#define INSET  PBL_IF_ROUND_ELSE(CHAT_WARP_SIDE_INSET, 6)
#define TEXT_WIDTH \
  (PBL_IF_ROUND_ELSE(WIDTH - 2 * INSET, (WIDTH <= 160 ? WIDTH - 18 : WIDTH * 84 / 100)) - 14)
#define REACTIONS_H    18
#define PILL_H         22
#define PREVIEW        (WIDTH <= 160 ? 132 : 220)
#define MAX_ROWS       20
#define MAX_MESSAGES   32
#define CHAT_PAGE_SIZE 8
#define GRID_TOP       PBL_IF_ROUND_ELSE(40, 6)
#define GRID_LEFT      PBL_IF_ROUND_ELSE(28, 16)
#define EMOJI_COLS     3
#define EMOJI_H        PBL_IF_COLOR_ELSE(60, 46)
#define GRID_WIDTH     PBL_IF_ROUND_ELSE(WIDTH - 56, WIDTH - 18)

static const char s_emoji[][5] = {"👍", "👎", "❤",  "😂", "🤣", "😊", "🙂", "😉", "😍", "🥰", "😘",
                                  "😎", "🤔", "🙄", "😅", "😬", "😐", "😴", "😢", "😭", "😱", "😡",
                                  "🤯", "🥺", "🥹", "🫠", "🤗", "🫡", "🤷", "🙏", "👏", "🙌", "👌",
                                  "✌",  "🤞", "👋", "💪", "👀", "🔥", "✨", "🎉", "🥳", "💯", "✅",
                                  "❌", "❓", "❗", "⭐", "💔", "💕", "🤝", "🍻", "☕", "🍕", "🎂",
                                  "🎁", "🚗", "🏠", "💤", "🕐", "🆗", "😀", "😃", "😄", "😁", "😇",
                                  "😈", "🤪", "🤩", "🤓", "😷", "🤒", "🤢", "🤮", "💩", "👻", "🙈",
                                  "😺", "🐶", "🌞", "🌙", "⚡", "🌈", "☔"};
#define MAX_GIFS  16
#define GIF_PITCH (GIF_H + 10)
#define GIF_H     (HEIGHT * 2 / 5)
#define FAV_COLS  3
#define FAV_PITCH PBL_MIN(WIDTH / FAV_COLS, CHAT_AVATAR_R * 2 + 26)
#define FAV_ROW_H (CHAT_AVATAR_R * 2 + 24)

typedef enum {
  Inbox,
  SearchResults
} ListMode;
typedef enum {
  List,
  Thread,
  Emoji,
  Keyboard,
  FullText,
  Gifs
} Screen;
typedef struct {
  ChatCursor cursor;
  int height, width;
  // Stale: the phone changed it, read it again.
  bool cached, stale;
  uint8_t flags, photos;
#ifndef CONFIG_PLATFORM_FLINT
  GSize sizes[5];
#endif
  char sender[65];
  // After the text.
  const char *reactions, *quote;
  char text[];
} Message;

typedef struct {
  Uuid id;
  GSize size;
} Gif;

typedef struct {
  Uuid id, target;
  struct ChatApp *app;
  AppTimer *confirmation;
  uint64_t deadline;
  uint16_t request;
  int height, width;
  bool finished;
  const char *status;
  char text[];
} Outgoing;

typedef struct {
  Uuid contact;
  ChatRow *chat;
  char title[65];
} Favourite;

typedef enum {
  MenuCompose,
  MenuInbox,
  MenuChat,
  MenuConfirm
} Menu;
typedef enum {
  DoNothing,
  // The app closed the menu, so it says nothing about the user.
  DoDismiss,
  DoContacts,
  DoSearch,
  DoInbox,
  DoOpen,
  DoVoice,
  DoSend,
  DoCanned,
  DoConfirm,
  DoEmoji,
  DoGlyph,
  DoType,
  DoBottom,
  DoFull,
  DoWallpaper,
  DoReact,
  DoReactGlyph,
  DoEdit,
  DoDelete,
  DoArchive,
  DoMarkRead,
  DoMarkUnread,
  DoGif
} Action;

#ifdef CONFIG_TOUCH
#define KEY_SUGGESTION 4
typedef struct {
  // -1 if there's no key.
  int8_t row, index;
} Key;
#endif

typedef struct ChatApp {
  Window window;
  struct pbl_wire_subscriber events, changes;
  Screen screen;
  ListMode list;
  ChatRow rows[MAX_ROWS], current;
  Favourite favourites[MAX_ROWS];
  int num_chats;
  int num_favourites;
  unsigned wallpaper;
  uint16_t open_id;
  ChatIndex inbox[MAX_ROWS];
  int count, selected, scroll;
  uint8_t buffer[ChatMaxReply];
  Message *messages[MAX_MESSAGES];
  int num_messages, offset, focus;
  // Up in the chat, scrolling back down a little shows the message bar over the messages.
  bool floating;
  int float_run;
  bool more, online, searching, restoring, truncated;
  // Save just the exclusive cursor for each block displaced by older history.
  ChatCursor boundaries[200 / CHAT_PAGE_SIZE];
  size_t depth;
  uint16_t page, full, search;
  Uuid waiting;
  Outgoing *pending[12];
  int num_pending;
  char draft[ChatMaxSend + 1], query[65];
  char *full_text;
  int full_offset;

  const char *status, *sync_status;
  AppTimer *wait_timer, *reload_timer;
  iOSNotifPrefs *prefs;
  struct pbl_string_list *canned;
  int emoji, emoji_scroll;
  ActionMenu *menu;
  ActionMenuLevel *root;
  Window *picker;
  Action action;
  bool resume, reveal;
  char choice[ChatMaxSend + 1];
  // What the menu, the emoji grid or an edited draft is about: a message, or a chat in the list.
  Uuid subject, reread_id;
  bool reacting, editing;
  // The message which the draft replies to, or invalid.
  Uuid replying;
  // What the open menu or dictation would reply to, if it is not cancelled.
  Uuid answering;
  // The newest message when this chat was last marked as read.
  Uuid read;
  // The newest message if it is on screen, or invalid.
  Uuid shown;
  // Someone used the watch, and it hasn't drawn the result yet.
  bool looking;
  uint16_t reread, act;
#ifndef CONFIG_PLATFORM_FLINT
  Gif gifs[MAX_GIFS];
  int num_gifs, gif, gif_scroll;
  uint16_t gif_request;
  char gif_query[65];
#endif
  char full_title[65], full_time[16];
#ifdef CONFIG_TOUCH
  AppTimer *tap_menu, *fling;
  Uuid tapped;
  uint64_t down_at, last_shift;
  struct {
    uint32_t ms;
    int16_t y;
  } path[8];
  int velocity, samples;
  bool touching;
#endif
#if PBL_ROUND
  ChatWarpMap warp;
#endif
  DictationSession *voice;
#ifdef CONFIG_TOUCH
  GPoint start, last;
  bool dragged;
  ChatTyping typing;
  Key pressed;
  AppTimer *repeat;
  int repeats;
  // The letters which the finger went over, and its path in the units of kb_words.
  char trace[41];
  struct pbl_wire_subscriber app_focus;
  uint8_t xs[64], ys[64], points;
  bool swiping;
  GPoint trail[10];
  int trail_len;
  // The phone knows more words. Its answer is used if nothing else was typed by then.
  uint16_t words_request;
#endif
} ChatApp;

static void prv_draw(ChatApp *app) {
  layer_mark_dirty(&app->window.layer);
}

static const char *prv_status(ChatApp *app, uint8_t code) {
  switch (code) {
    case ChatOk:
      return nullptr;
    case ChatUnsupported:
      return pbl_i18n_get("Not supported", app);
    case ChatNotFound:
      return pbl_i18n_get("Chat not found", app);
    case ChatSetup:
      return pbl_i18n_get("Set up Chat in the Pebble app", app);
    case ChatPermission:
      return pbl_i18n_get("Permission required", app);
    case ChatDisconnected:
      return pbl_i18n_get("Phone not connected", app);
    case ChatTimeout:
      return pbl_i18n_get("Not confirmed", app);
    default:
      return pbl_i18n_get("Could not update", app);
  }
}

static void prv_copy(char *out, size_t cap, ChatBytes bytes) {
  size_t len = PBL_MIN(cap - 1, bytes.size);
  while (len && len < bytes.size && (bytes.data[len] & 0xc0) == 0x80)
    --len;
  if (len)
    memcpy(out, bytes.data, len);
  out[len] = 0;
}

static void prv_string(char *out, size_t cap, const char *s) {
  prv_copy(out, cap, (ChatBytes){(const uint8_t *)s, strlen(s)});
}

static void prv_time(int64_t ms, char *out, size_t len) {
  time_t time = ms / 1000;
  struct pbl_tm *tm = pbl_override_localtime(&time);
  if (tm) {
    pbl_strftime(out, len, clock_is_24h_style() ? "%H:%M" : "%I:%M %p", tm);
    if (!clock_is_24h_style() && out[0] == '0')
      memmove(out, out + 1, strlen(out));
  }
}

static bool prv_read(ChatApp *app, BlobDBId db, const void *key, ChatRecord *record) {
  int len = chat_db_load(db, key, app->buffer, sizeof(app->buffer));
  return len > 0 && chat_decode_record(db, (ChatBytes){app->buffer, len}, record);
}

static void prv_row(ChatApp *app, ChatRow *row, const Uuid *id, const ChatRecord *record) {
  *row = (ChatRow){.id = *id, .flags = record->flags, .unread = record->unread};
  prv_copy(row->title, sizeof(row->title), record->title);
  if (record->contact.size) {
    row->has_contact = true;
    memcpy(&row->contact, record->contact.data, UUID_SIZE);
  }
  if (record->avatar.size) {
    row->has_avatar = true;
    row->hash = pbl_get_le32(record->avatar.data);
  }
  ChatRecord network;
  if (prv_read(app, BlobDBIdNetworks, &record->network, &network)) {
    row->icon = network.icon;
    row->actions = network.actions;
  }
}

static void prv_contacts(ChatApp *app) {
  SerializedSendTextPrefs *prefs = watch_app_prefs_get_send_text();
  int n = 0;
  for (int i = 0; prefs && i < prefs->num_contacts && n < MAX_ROWS; i++) {
    if (!prefs->contacts[i].is_fav)
      continue;
    const Uuid *id = &prefs->contacts[i].contact_uuid;
    Favourite *row = &app->favourites[n];
    int j;
    for (j = 0; j < n; j++) {
      if (uuid_equal(&app->favourites[j].contact, id))
        break;
    }
    if (j < n)
      continue;
    for (j = 0; j < app->count; j++) {
      if (app->rows[j].has_contact && uuid_equal(&app->rows[j].contact, id)) {
        *row = (Favourite){.contact = *id, .chat = &app->rows[j]};
        break;
      }
    }
    if (j == app->count) {
      Contact *contact = contacts_get_contact_by_uuid(id);
      if (!contact)
        continue;
      *row = (Favourite){.contact = *id};
      prv_string(row->title, sizeof(row->title),
                 attribute_get_string(&contact->attr_list, AttributeIdTitle,
                                      (char *)pbl_i18n_get("Unknown", app)));
      contacts_free_contact(contact);
    }
    n++;
  }
  app->num_favourites = n;
  pbl_free(prefs);
}

static ChatRow *prv_list_row(ChatApp *app, int index, ChatRow *scratch) {
  if (index >= 0)
    return &app->rows[index];
  Favourite *fav = &app->favourites[index + app->num_favourites];
  if (fav->chat)
    return fav->chat;
  *scratch = (ChatRow){.id = fav->contact, .favourite = true, .flags = ChatCanSend};
  prv_string(scratch->title, sizeof(scratch->title), fav->title);
  return scratch;
}

static int prv_first(ChatApp *app) {
  return app->list == Inbox ? -app->num_favourites : 0;
}
static int prv_list_y(ChatApp *app, int index) {
  int n = -prv_first(app);
  if (index < 0)
    return (index + n) / FAV_COLS * FAV_ROW_H;
  return (n ? (n + FAV_COLS - 1) / FAV_COLS * FAV_ROW_H + 4 : 0) + index * CHAT_ROW_H;
}
static void prv_align_list(ChatApp *app) {
  int range = PBL_MAX(0, prv_list_y(app, app->count) + HEADER_H - HEIGHT);
  int rest = (PBL_ROUND || app->list != Inbox || range < HEADER_H || app->reveal) ? 0 : HEADER_H;
  int pos = prv_list_y(app, app->selected);
  if (app->selected <= 0) {
    app->scroll = rest;
    if (app->selected < 0)
      app->scroll = PBL_MAX(rest, HEADER_H + pos + FAV_ROW_H + 4 - HEIGHT);
  } else
    app->scroll = PBL_MAX(
        rest, PBL_MIN(range,
                      pos + HEADER_H - (HEIGHT + PBL_IF_ROUND_ELSE(HEADER_H, 0) - CHAT_ROW_H) / 2));
}
static void prv_inbox(ChatApp *app) {
  Uuid selected = {};
  bool preserve = app->list == Inbox && app->selected >= 0 && app->selected < app->count;
  if (preserve)
    selected = app->rows[app->selected].id;
  app->count = 0;
  int n = chat_db_inbox(app->inbox, MAX_ROWS);
  for (int i = 0; i < n; i++) {
    ChatIndex *entry = app->inbox + i;
    ChatRecord record;
    if (!prv_read(app, BlobDBIdChats, &entry->id, &record))
      continue;
    ChatRow *row = app->rows + app->count++;
    prv_row(app, row, &entry->id, &record);
    if (preserve && uuid_equal(&row->id, &selected))
      app->selected = app->count - 1;
    if (entry->has_messages && prv_read(app, BlobDBIdChatMessages, &entry->newest.id, &record)) {
      prv_time(record.time, row->time, sizeof(row->time));
      if (record.sender.size) {
        prv_copy(row->preview, 65, record.sender);
        row->sender_len = strlen(row->preview);
        strcat(row->preview, ": ");
      }
      size_t prefix = strlen(row->preview);
      if (record.body.size)
        prv_copy(row->preview + prefix, sizeof(row->preview) - prefix, record.body);
      else
        prv_string(row->preview + prefix, sizeof(row->preview) - prefix,
                   pbl_i18n_get("Photo", app));
    }
  }
  app->num_chats = app->count;
  prv_contacts(app);
  app->selected = PBL_MAX(prv_first(app), PBL_MIN(app->selected, app->count - 1));
  prv_align_list(app);
}

#ifdef CONFIG_TOUCH
static void prv_release_key(ChatApp *app) {
  if (app->repeat)
    app_timer_cancel(app->repeat);
  app->repeat = nullptr;
  app->pressed.row = -1;
  app->swiping = false;
}
#endif

static void prv_stop_gesture(ChatApp *app) {
#ifdef CONFIG_TOUCH
  if (app->tap_menu)
    app_timer_cancel(app->tap_menu);
  if (app->fling)
    app_timer_cancel(app->fling);
  app->tap_menu = app->fling = nullptr;
  app->touching = false;
  prv_release_key(app);
#endif
}

static void prv_dismiss(ChatApp *app) {
  prv_stop_gesture(app);
  app->looking = false;
  if (app->menu) {
    app->action = DoDismiss;
    action_menu_close(app->menu, false);
  }
  if (app->picker && app_window_stack_contains_window(app->picker))
    app_window_stack_remove(app->picker, false);
}

static void prv_remove(ChatApp *app, int i) {
  app_free(app->messages[i]);
  --app->num_messages;
  memmove(app->messages + i, app->messages + i + 1, (app->num_messages - i) * sizeof(Message *));
}

static void prv_cancel(uint16_t *request) {
  if (*request)
    chat_cancel(*request);
  *request = 0;
}

static void prv_clear_draft(ChatApp *app) {
  app->draft[0] = 0;
  app->editing = false;
  app->replying = app->answering = UUID_INVALID;
#ifdef CONFIG_TOUCH
  prv_cancel(&app->words_request);
#endif
}

static void prv_cancel_full(ChatApp *app) {
  if (app->full)
    chat_cancel(app->full);
  app->full = 0;
}

static void prv_close_thread(ChatApp *app) {
  prv_dismiss(app);
  app->read = app->shown = UUID_INVALID;
  app->resume = false;
  app->searching = false;
  if (app->wait_timer)
    app_timer_cancel(app->wait_timer);
  app->wait_timer = nullptr;
  if (app->search)
    chat_cancel(app->search);
  app->search = 0;
  if (app->voice)
    dictation_session_stop(app->voice);
  if (app->open_id) {
    chat_ack_open(app->open_id, false);
    app->open_id = 0;
  }
  chat_images_clear();
  while (app->num_messages)
    prv_remove(app, app->num_messages - 1);
  if (app->page)
    chat_cancel(app->page);
  prv_cancel_full(app);
  app->page = 0;
  prv_cancel(&app->reread);
#ifndef CONFIG_PLATFORM_FLINT
  prv_cancel(&app->gif_request);
#endif
  app_free(app->full_text);
  app->full_text = nullptr;
  prv_clear_draft(app);
  app->reacting = false;
  app->screen = List;
  app->offset = 0;
  app->floating = false;
  app->focus = -1;
  app->depth = 0;
  app->restoring = false;
}

static const char *prv_preview(const Message *m, char *buf) {
  if (strlen(m->text) <= PREVIEW)
    return m->text;
  prv_string(buf, PREVIEW - 3, m->text);
  strcat(buf, " ...");
  return buf;
}

static void prv_add(ChatApp *app, const Uuid *id, ChatRecord *r, bool cached) {
  if (!uuid_equal(&app->current.id, (const Uuid *)r->chat.data))
    return;
  for (int i = 0; i < app->num_messages; i++) {
    if (uuid_equal(id, &app->messages[i]->cursor.id)) {
      if (!cached)
        return;
      prv_remove(app, i);
      break;
    }
  }
  Message *m =
      app_zalloc(sizeof(*m) + r->body.size + 1 + r->reactions.size + 1 + r->quote.size + 1);
  if (!m) {
    app->status = prv_status(app, ChatFailed);
    return;
  }
  if (app->num_messages == MAX_MESSAGES) {
    // When restoring newer rows the oldest can be requested again.
    prv_remove(app, MAX_MESSAGES - 1);
    app->more = true;
  }
  m->cursor = (ChatCursor){*id, r->time};
  m->flags = r->flags;
  m->cached = cached;
  prv_copy(m->sender, sizeof(m->sender), r->sender);
  prv_copy(m->text, r->body.size + 1, r->body);
  prv_copy(m->text + r->body.size + 1, r->reactions.size + 1, r->reactions);
  m->reactions = m->text + r->body.size + 1;
  char *quote = m->text + r->body.size + 1 + r->reactions.size + 1;
  prv_copy(quote, r->quote.size + 1, r->quote);
  m->quote = quote;
  char preview[PREVIEW + 1];
  const char *body = prv_preview(m, preview);
  int col = !PBL_ROUND && WIDTH > 160 && (app->current.flags & 1) ? 24 : 0;
  int inner = PBL_MIN(TEXT_WIDTH, WIDTH - col - 30);
  if (r->photos.size)
    m->photos = r->photos.data[0];
#ifndef CONFIG_PLATFORM_FLINT
  if (m->photos)
    inner = WIDTH - 2 * INSET - col - 14;
#endif
  m->height = 7 + (*m->sender ? 16 : 0) + (*body ? chat_view_height(body, inner) : 0);
  m->width = PBL_MAX(
      40,
      PBL_MIN(inner, PBL_MAX(chat_view_name_width(m->sender), chat_view_width(body, inner))) + 14);
  if (m->photos) {
#ifdef CONFIG_PLATFORM_FLINT
    m->width =
        PBL_MAX(m->width, PBL_MIN(inner, chat_view_width(pbl_i18n_get("Photo", app), inner)) + 14);
    m->height += 24;
#else
    const uint8_t *p = r->photos.data + 1;
    for (int i = 0; i < m->photos; i++) {
      int w = pbl_get_le16(p + 1), h = pbl_get_le16(p + 3);
      int width = PBL_MIN(w, inner + 10);
      int height = PBL_MAX(1, width * h / w);
      if (height > 120) {
        width = PBL_MAX(1, 120 * w / h);
        height = 120;
      }
      m->sizes[i] = GSize(width, height);
      m->width = PBL_MAX(width + 4, m->width);
      m->height += height + 3;
      p += 1 + p[0];
    }
#endif
  }
  if (m->photos && !*m->sender)
    m->height--;
  if (*m->quote) {
    m->height += 16;
    m->width = PBL_MAX(m->width, PBL_MIN(inner, chat_view_name_width(m->quote) + 6) + 14);
  }
  if (*m->reactions) {
    m->height += REACTIONS_H;
    m->width = PBL_MAX(m->width, PBL_MIN(inner, chat_view_name_width(m->reactions)) + 14);
  }
  int i = app->num_messages++;
  while (i && chat_cursor_compare(&m->cursor, &app->messages[i - 1]->cursor) > 0) {
    app->messages[i] = app->messages[i - 1];
    --i;
  }
  app->messages[i] = m;
}

static int prv_distance(ChatApp *app, int i) {
  int distance = 0;
  for (int j = 0; j < i; j++)
    distance += app->messages[j]->height + 5;
  return distance;
}

static void prv_sync(ChatApp *app) {
  if (app->current.favourite || app->depth)
    return;
  bool focused = app->focus >= 0 && app->focus < app->num_messages;
  Uuid focus = {};
  if (focused)
    focus = app->messages[app->focus]->cursor.id;
  int anchor = 0;
  while (anchor + 1 < app->num_messages && prv_distance(app, anchor + 1) <= app->offset)
    ++anchor;
  bool preserve = app->offset && app->num_messages;
  Uuid id = {};
  if (preserve)
    id = app->messages[anchor]->cursor.id;
  int delta = app->offset - prv_distance(app, anchor);
  // Retain a displaced row only if it bridges a loaded page.
  ChatCursor rows[10];
  int n = chat_db_thread(&app->current.id, rows, 10);
  if (n < 0)
    return;
  bool has_pages = false;
  for (int i = app->num_messages - 1; i >= 0; i--) {
    Message *m = app->messages[i];
    if (!m->cached)
      has_pages = true;
    else if (has_pages && n == 10 && chat_cursor_compare(&m->cursor, &rows[n - 1]) < 0)
      m->cached = false;
    else
      prv_remove(app, i);
  }
  for (int i = 0; i < n; i++) {
    ChatRecord record;
    if (prv_read(app, BlobDBIdChatMessages, &rows[i].id, &record))
      prv_add(app, &rows[i].id, &record, true);
  }
  app->focus = -1;
  app->offset = 0;
  for (int i = 0; i < app->num_messages; i++) {
    if (preserve && uuid_equal(&id, &app->messages[i]->cursor.id))
      app->offset = prv_distance(app, i) + delta;
    if (focused && uuid_equal(&focus, &app->messages[i]->cursor.id))
      app->focus = i;
  }
  if (app->focus < 0)
    prv_cancel_full(app);
}

static void prv_fetch(ChatApp *app, ChatCursor before, bool restoring) {
  if (app->page || !app->online)
    return;
  app->restoring = restoring;
  int id = chat_request(&(ChatRequest){
    .command = ChatGetMessages,
    .target = app->current.id,
    .time = before.time,
    .message = before.id,
    .count = restoring
                 ? CHAT_PAGE_SIZE
                 : PBL_MIN(CHAT_PAGE_SIZE, 200 - app->num_messages - app->depth * CHAT_PAGE_SIZE)
  });
  if (id > 0)
    app->page = id;
  else
    app->status = prv_status(app, ChatFailed);
}

static void prv_page(ChatApp *app) {
  if (app->more && app->depth * CHAT_PAGE_SIZE + app->num_messages < 200)
    prv_fetch(app,
              app->num_messages ? app->messages[app->num_messages - 1]->cursor
                                : (ChatCursor){.time = INT64_MAX},
              false);
}

static void prv_newer(ChatApp *app) {
  if (!app->depth || app->page)
    return;
  if (app->depth == 1) {
    ChatCursor rows[10];
    if (chat_db_thread(&app->current.id, rows, 10) >= CHAT_PAGE_SIZE &&
        chat_cursor_compare(&rows[CHAT_PAGE_SIZE - 1], &app->boundaries[0]) <= 0) {
      app->depth = 0;
      app->offset = PBL_MAX(1, app->offset);
      prv_sync(app);
      return;
    }
  }
  prv_fetch(app, app->depth > 1 ? app->boundaries[app->depth - 2] : (ChatCursor){.time = INT64_MAX},
            true);
}

static bool prv_can(const ChatRow *chat, uint8_t action) {
  return chat->actions & (1 << action);
}

static void prv_mark_read(ChatApp *app) {
  if (uuid_is_invalid(&app->shown) || uuid_equal(&app->read, &app->shown) || !app->current.unread ||
      !prv_can(&app->current, ChatMarkRead))
    return;
  if (chat_request(&(
          ChatRequest){.command = ChatAct, .action = ChatMarkRead, .target = app->current.id}) > 0)
    app->read = app->shown;
}
// Someone used the watch, so they see what is on it now and what is drawn next. Without that, the
// chat can stay on the screen with nobody looking.
static void prv_look(ChatApp *app) {
  prv_mark_read(app);
  app->looking = true;
  prv_draw(app);
}
static void prv_drawn(ChatApp *app) {
  bool newest = (app->screen == Thread || app->screen == Keyboard) && app->num_messages &&
                !app->offset && !app->depth;
  app->shown = newest ? app->messages[0]->cursor.id : UUID_INVALID;
  if (app->looking)
    prv_mark_read(app);
  // What was asked for can still be on its way.
  if (!app->page)
    app->looking = false;
}

static void prv_open(ChatApp *app, const ChatRow *row) {
  prv_close_thread(app);
  app->act = 0;
  app->status = nullptr;
  app->screen = Thread;
  app->current = *row;
  app->more = !row->favourite;
  app->searching = false;
  prv_sync(app);
  if (!app->num_messages)
    prv_page(app);
  if (!(row->flags & ChatCanSend) && app->num_messages)
    app->focus = 0;
  prv_look(app);
}

static void prv_wait_failed(void *context) {
  ChatApp *app = context;
  app->wait_timer = nullptr;
  app->status = prv_status(app, ChatNotFound);
  prv_draw(app);
}

static void prv_link(ChatApp *app, const Uuid *id) {
  ChatRecord record;
  if (prv_read(app, BlobDBIdChats, id, &record)) {
    ChatRow row;
    prv_row(app, &row, id, &record);
    prv_open(app, &row);
  } else {
    prv_close_thread(app);
    app->list = Inbox;
    app->searching = false;
    prv_inbox(app);
    app->waiting = *id;
    app->wait_timer = app_timer_register(4000, prv_wait_failed, app);
    if (!app->wait_timer)
      prv_wait_failed(app);
  }
}

static void prv_drop_pending(ChatApp *app, int i) {
  Outgoing *msg = app->pending[i];
  if (msg->request)
    chat_cancel(msg->request);
  if (msg->confirmation)
    app_timer_cancel(msg->confirmation);
  app_free(msg);
  --app->num_pending;
  memmove(app->pending + i, app->pending + i + 1, (app->num_pending - i) * sizeof(Outgoing *));
}

static void prv_reload(void *context) {
  ChatApp *app = context;
  app->reload_timer = nullptr;
  for (int i = app->num_pending - 1; i >= 0; --i) {
    if (chat_db_length(BlobDBIdChatMessages, (uint8_t *)&app->pending[i]->id, UUID_SIZE) > 0)
      prv_drop_pending(app, i);
  }
  if (app->list != SearchResults &&
      (app->screen == List || app->current.favourite || app->searching))
    prv_inbox(app);
  if (app->wait_timer && chat_db_length(BlobDBIdChats, (uint8_t *)&app->waiting, 16) > 0)
    prv_link(app, &app->waiting);
  if (app->screen != List && !app->searching) {
    ChatRecord record;
    if (app->current.favourite) {
      for (int i = 0; i < app->num_chats; ++i) {
        ChatRow *row = &app->rows[i];
        if (row->has_contact && uuid_equal(&row->contact, &app->current.id)) {
          for (int j = 0; j < app->num_pending; ++j) {
            if (uuid_equal(&app->pending[j]->target, &app->current.id))
              app->pending[j]->target = row->id;
          }
          app->current = *row;
          app->more = true;
          break;
        }
      }
    } else if (prv_read(app, BlobDBIdChats, &app->current.id, &record)) {
      prv_row(app, &app->current, &app->current.id, &record);
      if (!(app->current.flags & ChatCanSend)) {
        if (app->voice)
          dictation_session_stop(app->voice);
        prv_dismiss(app);
        if (app->screen == Emoji || app->screen == Keyboard || app->screen == Gifs)
          app->screen = Thread;
#ifndef CONFIG_PLATFORM_FLINT
        prv_cancel(&app->gif_request);
#endif
        app->reacting = false;
        prv_clear_draft(app);
      }
    }
    prv_sync(app);
  }
  prv_draw(app);
}

static void prv_canned(ChatApp *app) {
  ios_notif_pref_db_free_prefs(app->prefs);
  app->canned = nullptr;
  app->prefs = ios_notif_pref_db_get_prefs((const uint8_t *)SEND_TEXT_NOTIF_PREF_KEY,
                                           strlen(SEND_TEXT_NOTIF_PREF_KEY));
  if (app->prefs) {
    TimelineItemAction *action =
        timeline_item_action_group_find_reply_action(&app->prefs->action_group);
    if (action)
      app->canned = attribute_get_string_list(&action->attr_list, AttributeIdCannedResponses);
  }
}

static void prv_changed(void *data, void *context) {
  ChatApp *app = context;
  struct blob_db_change change = {};
  if (!blob_db_get_change(data, &change))
    return;
  BlobDBId db = change.event.db_id;
  if (change.lost || db == BlobDBIdiOSNotifPref) {
    prv_dismiss(app);
    prv_canned(app);
    prv_draw(app);
  }
  if (!change.lost && db != BlobDBIdContacts && db != BlobDBIdWatchAppPrefs &&
      (db < BlobDBIdChats || db > BlobDBIdNetworks))
    return;
  if (db == BlobDBIdChats && change.event.type == BlobDBEventTypeDelete &&
      change.event.key_len == UUID_SIZE && app->screen != List && !app->searching &&
      !memcmp(change.event.key, &app->current.id, UUID_SIZE)) {
    prv_close_thread(app);
    app->list = Inbox;
    app->status = prv_status(app, ChatNotFound);
  }
  if (db == BlobDBIdChats && change.event.type == BlobDBEventTypeFlush) {
    prv_close_thread(app);
    while (app->num_pending)
      prv_drop_pending(app, app->num_pending - 1);
    app->list = Inbox;
    app->searching = false;
    app->count = app->scroll = app->selected = 0;
  }
  if (!app->reload_timer)
    app->reload_timer = app_timer_register(100, prv_reload, app);
  if (!app->reload_timer)
    prv_reload(app);
}

static void prv_unconfirmed(void *context) {
  Outgoing *msg = context;
  msg->confirmation = nullptr;
  msg->status = prv_status(msg->app, ChatTimeout);
  prv_draw(msg->app);
}

// Read the messages the phone changed again, one at a time.
static void prv_reread(ChatApp *app) {
  for (int i = 0; app->screen != List && !app->reread && i < app->num_messages; i++) {
    Message *m = app->messages[i];
    if (!m->stale)
      continue;
    // The cursor is exclusive.
    ChatCursor before = m->cursor;
    uint8_t *bytes = (uint8_t *)&before.id;
    for (int j = UUID_SIZE - 1; j >= 0 && !++bytes[j]; j--) {
    }
    int request = chat_request(&(ChatRequest){
      .command = ChatGetMessages,
      .target = app->current.id,
      .time = before.time,
      .message = before.id,
      .count = 1
    });
    // Offline or busy: the next event tries again.
    if (request <= 0)
      return;
    m->stale = false;
    app->reread = request;
    app->reread_id = m->cursor.id;
  }
}

// Rows from BlobDB are updated by the phone. An older one's change isn't announced.
static void prv_mark_stale(ChatApp *app, const Uuid *id) {
  if (uuid_equal(&app->reread_id, id))
    prv_cancel(&app->reread);
  for (int i = 0; i < app->num_messages; i++) {
    Message *m = app->messages[i];
    if (!m->cached && uuid_equal(&m->cursor.id, id))
      m->stale = true;
  }
}

static void prv_scroll(ChatApp *app, int delta);

static void prv_replace(ChatApp *app, ChatReply *reply) {
  for (int i = 0; i < app->num_messages; i++) {
    if (!uuid_equal(&app->messages[i]->cursor.id, &app->reread_id) || app->messages[i]->cached)
      continue;
    prv_remove(app, i);
    ChatBytes key, row;
    ChatRecord record;
    if (chat_next_row(&reply->rows, &key, &row) && chat_decode_message(row, &record, false) &&
        uuid_equal((const Uuid *)key.data, &app->reread_id))
      prv_add(app, &app->reread_id, &record, false);
    app->focus = PBL_MIN(app->focus, app->num_messages - 1);
    // Its height may have changed.
    prv_scroll(app, 0);
    return;
  }
}

static void prv_act(ChatApp *app, uint8_t action, const Uuid *chat, const Uuid *message,
                    const char *text) {
  int result = chat_request(&(ChatRequest){
    .command = ChatAct,
    .action = action,
    .target = *chat,
    .message = *message,
    .body = text
  });
  app->act = PBL_MAX(0, result);
  app->status = result > 0 ? pbl_i18n_get("Updating", app)
                           : prv_status(app, app->online ? ChatFailed : ChatDisconnected);
}

#ifndef CONFIG_PLATFORM_FLINT
// Tiles stay inside the round display when they are centred.
#define GIF_W PBL_IF_ROUND_ELSE(200, WIDTH - 2 * INSET - 10)

// The first row is for searching.
static int prv_gif_y(ChatApp *app, int i) {
  return HEADER_H + 6 + (i ? 36 + (i - 1) * GIF_PITCH : 0) - app->gif_scroll;
}

static int prv_gif_range(ChatApp *app) {
  return PBL_MAX(0, prv_gif_y(app, app->num_gifs + 1) + app->gif_scroll - HEIGHT + BOTTOM);
}

static void prv_align_gifs(ChatApp *app) {
  int center = prv_gif_y(app, app->gif) + app->gif_scroll + (app->gif ? GIF_H : 28) / 2;
  app->gif_scroll = PBL_MAX(0, PBL_MIN(center - (HEIGHT + HEADER_H) / 2, prv_gif_range(app)));
}

static void prv_find_gifs(ChatApp *app, const char *query) {
  prv_cancel(&app->gif_request);
  prv_string(app->gif_query, sizeof(app->gif_query), query);
  app->screen = Gifs;
  app->num_gifs = app->gif = app->gif_scroll = 0;
  int id = chat_request(
      &(ChatRequest){.command = ChatGifs, .target = app->current.id, .title = app->gif_query});
  app->gif_request = PBL_MAX(0, id);
  app->status = id > 0 ? nullptr : prv_status(app, app->online ? ChatFailed : ChatDisconnected);
}
#endif

#ifdef CONFIG_TOUCH
static void prv_phone_words(ChatApp *app, ChatBytes found);
#endif

static void prv_reply(ChatApp *app, ChatEvent *event) {
  ChatReply reply = {};
  if (event->command == ChatOpen && !event->id) {
    prv_link(app, (const Uuid *)event->packet.data);
    return;
  }
  if (event->packet.data && !chat_decode_reply(event->packet, &reply))
    return;
  ChatBytes key, row;
  ChatRecord record;
  const char *status = prv_status(app, event->status);
  switch (event->command) {
    case ChatOpen: {
      ChatRow target;
      bool shown =
          chat_decode_record(BlobDBIdChats, reply.rows, &record) && (record.flags & ChatCanSend);
      if (shown) {
        prv_row(app, &target, (const Uuid *)reply.open_id.data, &record);
        prv_open(app, &target);
        prv_copy(app->draft, sizeof(app->draft), reply.draft);
        app->open_id = event->id;
        prv_draw(app);
      } else {
        chat_ack_open(event->id, false);
      }
      break;
    }
    case ChatAppOpened:
      app->sync_status = status;
      break;
    case ChatFind:
    case ChatSearch:
      if (event->command == ChatSearch && event->id != app->search)
        return;
      if (event->command == ChatSearch)
        app->search = 0;
      app->status = status;
      prv_close_thread(app);
      if (event->status != ChatOk || !reply.count) {
        app->list = Inbox;
        prv_inbox(app);
        if (!status)
          app->status = prv_status(app, ChatNotFound);
        break;
      }
      if (event->command == ChatSearch) {
        app->list = SearchResults;
        app->count = app->selected = app->scroll = 0;
      }
      for (int i = 0; i < reply.count; i++) {
        if (!chat_next_row(&reply.rows, &key, &row) ||
            !chat_decode_record(BlobDBIdChats, row, &record))
          break;
        ChatRow target;
        prv_row(app, &target, (const Uuid *)key.data, &record);
        if (event->command == ChatFind)
          prv_open(app, &target);
        else
          app->rows[app->count++] = target;
      }
      break;
    case ChatAct:
      // Only the latest action, in the chat or list it was made in, has a status to show.
      if (event->id == app->act) {
        app->act = 0;
        app->status = status;
      }
      if (!status)
        prv_mark_stale(app, &event->message);
      else
        app->read = UUID_INVALID;
      break;
#ifdef CONFIG_TOUCH
    case ChatWords:
      if (event->id == app->words_request) {
        app->words_request = 0;
        if (!status && app->screen == Keyboard)
          prv_phone_words(app, reply.draft);
      }
      return;
#endif
#ifndef CONFIG_PLATFORM_FLINT
    case ChatGifs:
      if (event->id != app->gif_request)
        return;
      app->gif_request = 0;
      app->status = status;
      while (app->num_gifs < MAX_GIFS && chat_next_row(&reply.rows, &key, &row) &&
             chat_decode_message(row, &record, false)) {
        if (!record.photos.size || !record.photos.data[0])
          continue;
        const uint8_t *p = record.photos.data + 2;
        int w = pbl_get_le16(p), h = pbl_get_le16(p + 2);
        int height = PBL_MAX(1, PBL_MIN(GIF_H, GIF_W * h / w));
        app->gifs[app->num_gifs++] = (Gif){
          *(const Uuid *)key.data, GSize(PBL_MAX(1, PBL_MIN(GIF_W, height * w / h)), height)
        };
      }
      if (!status && !app->num_gifs)
        app->status = pbl_i18n_get("No GIFs found", app);
      app->gif = app->num_gifs ? 1 : 0;
      prv_align_gifs(app);
      break;
#endif
    case ChatGetMessages: {
      if (event->id == app->reread) {
        app->reread = 0;
        if (!status)
          prv_replace(app, &reply);
        else if (event->status == ChatDisconnected)
          prv_mark_stale(app, &app->reread_id);
        return;
      }
      if (event->id != app->page)
        return;
      app->page = 0;
      app->status = status;
      if (status) {
        break;
      }
      // Keep the viewport anchored while the bounded message window slides.
      int count = app->num_messages;
      if (!app->restoring) {
        app->more = reply.more;
        if (count + reply.count > MAX_MESSAGES) {
          app->boundaries[app->depth++] = app->messages[CHAT_PAGE_SIZE - 1]->cursor;
          int removed = prv_distance(app, CHAT_PAGE_SIZE);
          for (int i = 0; i < CHAT_PAGE_SIZE; ++i)
            prv_remove(app, 0);
          app->offset = PBL_MAX(0, app->offset - removed);
          app->focus = PBL_MAX(-1, app->focus - CHAT_PAGE_SIZE);
        }
      }
      ChatCursor last = {.time = INT64_MAX};
      int anchor = PBL_MAX(0, app->focus);
      ChatCursor visible = {};
      int distance = 0;
      if (app->restoring) {
        visible = app->messages[anchor]->cursor;
        distance = prv_distance(app, anchor);
      }
      for (int i = 0; i < reply.count; i++) {
        if (!chat_next_row(&reply.rows, &key, &row) || !chat_decode_message(row, &record, false))
          break;
        ChatCursor cursor = {*(const Uuid *)key.data, record.time};
        if (!i || chat_cursor_compare(&cursor, &last) < 0)
          last = cursor;
        if (!app->restoring || chat_cursor_compare(&cursor, &app->boundaries[app->depth - 1]) >= 0)
          prv_add(app, &cursor.id, &record, false);
      }
      if (app->restoring) {
        for (int i = 0; i < app->num_messages; ++i) {
          if (uuid_equal(&visible.id, &app->messages[i]->cursor.id)) {
            app->offset += prv_distance(app, i) - distance;
            if (app->focus >= 0)
              app->focus = i;
            break;
          }
        }
        if (app->focus >= app->num_messages)
          app->focus = app->num_messages - 1;
        if (reply.more && chat_cursor_compare(&last, &app->boundaries[app->depth - 1]) > 0)
          prv_fetch(app, last, true);
        else
          --app->depth;
      }
      break;
    }
    case ChatGetFullText:
      if (event->id != app->full)
        return;
      app->full = 0;
      if (app->screen != Thread || app->focus < 0 || app->focus >= app->num_messages ||
          !uuid_equal(&event->message, &app->messages[app->focus]->cursor.id))
        return;
      app->status = status;
      if (status) {
        break;
      }
      if (chat_next_row(&reply.rows, &key, &row) && chat_decode_message(row, &record, true)) {
        app->full_text = app_malloc(record.body.size + 1);
        if (app->full_text) {
          prv_copy(app->full_text, record.body.size + 1, record.body);
          app->full_offset = 0;
          app->truncated = record.flags & ChatTruncated;
          app->screen = FullText;
        } else
          app->status = prv_status(app, ChatFailed);
      }
      break;
    case ChatSend:
      for (int i = 0; i < app->num_pending; ++i) {
        Outgoing *msg = app->pending[i];
        if (event->id != msg->request || !uuid_equal(&event->message, &msg->id))
          continue;
        msg->request = 0;
        if (event->status == ChatTimeout || event->status == ChatDisconnected)
          msg->status = prv_status(app, ChatTimeout);
        else if (status) {
          msg->finished = true;
          msg->status = pbl_i18n_get("Not sent", app);
          if (uuid_equal(&msg->target, &app->current.id))
            app->status = status;
        } else if (chat_db_history_empty()) {
          // With history disabled the phone acknowledges sends without writing a row.
          msg->finished = true;
          msg->status = pbl_i18n_get("Sent", app);
        } else {
          // A successful Result can precede the authoritative BlobDB row.
          uint64_t now = pbl_uptime_ms();
          if (app->online && now < msg->deadline)
            msg->confirmation = app_timer_register(msg->deadline - now, prv_unconfirmed, msg);
          if (!msg->confirmation)
            prv_unconfirmed(msg);
        }
        break;
      }
      break;
  }
}

static void prv_events(void *data, void *context) {
  ChatApp *app = context;
  bool online = chat_connected();
  if (online != app->online) {
    app->online = online;
    if (!online) {
      for (int i = 0; i < app->num_pending; ++i) {
        Outgoing *msg = app->pending[i];
        if (msg->confirmation) {
          app_timer_cancel(msg->confirmation);
          prv_unconfirmed(msg);
        }
      }
    }
    // Keep an already displayed photo while offline. A reconnect retries missing tiles.
    if (online)
      chat_images_clear();
    app->status = nullptr;
    app->sync_status = online ? pbl_i18n_get("Updating", app) : prv_status(app, ChatDisconnected);
  }
  ChatEvent event;
  while (chat_take(&event)) {
    prv_reply(app, &event);
    pbl_free((void *)event.packet.data);
  }
  prv_reread(app);
  prv_draw(app);
}

static void prv_send(ChatApp *app) {
  for (size_t len = strlen(app->draft); len && app->draft[len - 1] == ' ';)
    app->draft[--len] = 0;
  if (!app->draft[0] || !(app->current.flags & ChatCanSend))
    return;
  if (app->editing) {
    prv_act(app, ChatEdit, &app->current.id, &app->subject, app->draft);
    prv_clear_draft(app);
    app->resume = false;
    app->screen = Thread;
    return;
  }
  if (app->num_pending == PBL_ARRAY_SIZE(app->pending)) {
    for (int i = app->num_pending - 1; i >= 0; --i) {
      if (app->pending[i]->finished) {
        prv_drop_pending(app, i);
        break;
      }
    }
  }
  if (app->num_pending == PBL_ARRAY_SIZE(app->pending)) {
    app->status = pbl_i18n_get("Too many pending messages", app);
    return;
  }
  Outgoing *msg = app_malloc(sizeof(*msg) + strlen(app->draft) + 1);
  if (!msg) {
    app->status = prv_status(app, ChatFailed);
    return;
  }
  Uuid id;
  uuid_generate(&id);
  int result = chat_request(&(ChatRequest){
    .command = ChatSend,
    .message = id,
    .target = app->current.id,
    .contact = app->current.favourite,
    .reply_to = app->replying,
    .body = app->draft
  });
  if (result < 0) {
    app_free(msg);
    app->status = prv_status(app, app->online ? ChatFailed : ChatDisconnected);
    return;
  }
  *msg = (Outgoing){
    .app = app,
    .deadline = pbl_uptime_ms() + ChatSendTimeoutMs,
    .request = result,
    .id = id,
    .target = app->current.id,
    .status = pbl_i18n_get("Sending...", app),
    .width = PBL_MAX(40, chat_view_width(app->draft, TEXT_WIDTH) + 14),
    .height = chat_view_height(app->draft, TEXT_WIDTH) + 12
  };
  strcpy(msg->text, app->draft);
  memmove(app->pending + 1, app->pending, app->num_pending * sizeof(Outgoing *));
  app->status = nullptr;
  if (app->depth) {
    if (app->page)
      chat_cancel(app->page);
    app->page = 0;
    while (app->num_messages)
      prv_remove(app, 0);
    app->depth = 0;
    app->more = true;
    prv_sync(app);
    if (!app->num_messages)
      prv_page(app);
  }
  app->pending[0] = msg;
  app->num_pending++;
  prv_clear_draft(app);
  app->resume = false;
  app->offset = 0;
  app->floating = false;
  app->focus = -1;
  app->screen = Thread;
}

static void prv_search(ChatApp *app) {
  app->screen = List;
  app->searching = false;
  if (!app->query[0])
    return;
  int id = chat_request(&(ChatRequest){.command = ChatSearch, .title = app->query});
  if (id > 0) {
    if (app->search)
      chat_cancel(app->search);
    app->search = id;
    app->status = pbl_i18n_get("Searching", app);
  } else
    app->status = prv_status(app, app->online ? ChatFailed : ChatDisconnected);
}

static void prv_aim(ChatApp *app) {
  bool focused = app->focus >= 0 && app->focus < app->num_messages;
  app->answering = focused ? app->messages[app->focus]->cursor.id : UUID_INVALID;
}
// What is written next answers that message, or continues the draft.
static void prv_target(ChatApp *app, bool keep_draft) {
  if (!uuid_is_invalid(&app->answering) || !keep_draft || !*app->draft)
    app->replying = app->answering;
}
static void prv_dictated(DictationSession *session, DictationSessionStatus status, char *text,
                         void *context) {
  ChatApp *app = context;
  if (status == DictationSessionStatusSuccess && text) {
#ifndef CONFIG_PLATFORM_FLINT
    if (app->screen == Gifs) {
      prv_find_gifs(app, text);
      prv_draw(app);
      return;
    }
#endif
    if (app->searching) {
      prv_string(app->query, sizeof(app->query), text);
      prv_search(app);
    } else {
      if (!app->editing)
        prv_target(app, true);
      prv_string(app->draft, sizeof(app->draft), text);
      app->screen = Thread;
      app->focus = -1;
      app->offset = 0;
      app->resume = false;
    }
  }
  if (!app->draft[0])
    app->editing = false;
  app->searching = false;
  prv_look(app);
}

static void prv_dictate(ChatApp *app) {
  if (!app->voice)
    app->voice = dictation_session_create(ChatMaxSend, prv_dictated, app);
  if (!app->voice || dictation_session_start(app->voice) != DictationSessionStatusSuccess) {
    app->status = prv_status(app, ChatUnsupported);
    app->searching = false;
    if (!app->draft[0])
      app->editing = false;
  }
}

#ifdef CONFIG_TOUCH
// Ask for words which start with keys, or are swiped along them.
static void prv_ask_words(ChatApp *app, const char *keys, size_t len, bool swiped) {
  static const char hex[] = "0123456789abcdef";
  char path[4 * PBL_ARRAY_SIZE(app->xs) + 1];
  int n = 0;
  for (int i = 0; swiped && i < app->points; i++) {
    path[n++] = hex[app->xs[i] >> 4];
    path[n++] = hex[app->xs[i] & 15];
    path[n++] = hex[app->ys[i] >> 4];
    path[n++] = hex[app->ys[i] & 15];
  }
  path[n] = 0;
  // The words just before are enough.
  char before[101];
  size_t start = len > sizeof(before) - 1 ? len - (sizeof(before) - 1) : 0;
  while (((uint8_t)app->draft[start] & 0xc0) == 0x80)
    ++start;
  memcpy(before, app->draft + start, len - start);
  before[len - start] = 0;
  int id =
      app->online
          ? chat_request(&(
                ChatRequest){.command = ChatWords, .title = keys, .subtitle = path, .body = before})
          : 0;
  app->words_request = PBL_MAX(0, id);
}

// Ask the phone about the word being typed.
static void prv_typed(ChatApp *app) {
  prv_cancel(&app->words_request);
  if (app->typing.prefix[0])
    prv_ask_words(app, app->typing.prefix, app->typing.word_start, false);
}

static void prv_phone_words(ChatApp *app, ChatBytes found) {
  ChatTyping *t = &app->typing;
  if (!found.size)
    return;
  bool any = false;
  while (found.size) {
    const uint8_t *end = memchr(found.data, '\n', found.size);
    size_t len = end ? (size_t)(end - found.data) : found.size;
    if (len && len < KB_WORD_MAX) {
      // Only the watch knows where each key was tapped, so its corrections stay first.
      if (!any)
        t->suggestions = t->prefix[0] ? t->corrections : 0;
      any = true;
      char word[KB_WORD_MAX];
      prv_copy(word, sizeof(word), (ChatBytes){found.data, len});
      chat_typing_add_word(t, word);
    }
    len += end != nullptr;
    found.data += len;
    found.size -= len;
  }
  if (any && !t->prefix[0])
    chat_typing_put_swiped(t);
}

static void prv_keyboard(ChatApp *app) {
  app->screen = Keyboard;
  app->last_shift = 0;
  prv_release_key(app);
  chat_typing_start(&app->typing, app->draft, sizeof(app->draft), app->editing);
  prv_typed(app);
}

#define NO_KEY ((Key){-1, -1})
#define KEY_H  (chat_key_rect(1, 0).origin.y - chat_key_rect(0, 0).origin.y)

static Key prv_key_at(ChatApp *app, GPoint p) {
  int top = chat_key_rect(0, 0).origin.y - 1;
  if (p.y < top) {
    int i = p.x * 3 / WIDTH;
    if (p.y >= top - 25 && i >= 0 && i < app->typing.suggestions)
      return (Key){KEY_SUGGESTION, i};
    // A finger this close meant a letter.
    if (p.y < top - 5)
      return NO_KEY;
  }
  if (p.y > top + 4 * KEY_H + 10)
    return NO_KEY;
  int row = PBL_MAX(0, PBL_MIN(3, (p.y - top) / KEY_H)), i = 0;
  while (i < kb_row_key_count(row) - 1 && p.x >= chat_key_rect(row, i + 1).origin.x - 1)
    ++i;
  return (Key){row, i};
}

static bool prv_is_shift(Key key) {
  return key.row == 2 && key.index == 0;
}
static bool prv_is_delete(Key key) {
  return key.row == 2 && key.index == 8;
}
// What it types, or 0.
static char prv_key_char(ChatApp *app, Key key) {
  if (key.row < 0 || key.row > 3 || prv_is_shift(key) || prv_is_delete(key) ||
      (key.row == 3 && (!key.index || key.index == 4)))
    return 0;
  char label[2];
  return chat_key(key.row, key.index, app->typing.symbols, app->typing.shift, label)[0];
}
static bool prv_is_letter(ChatApp *app, Key key) {
  return !app->typing.symbols && key.row < 3 && prv_key_char(app, key);
}

// Put a point on the word engine's 160 x 48 grid, whatever the shape of the key rows.
static void prv_grid_point(GPoint p, uint8_t *x, uint8_t *y) {
  int dy = (p.y - chat_key_rect(0, 0).origin.y + 1) * 16 / KEY_H;
  *y = PBL_MAX(0, PBL_MIN(47, dy));
  int row = *y / 16;
  GRect first = chat_key_rect(row, 0), last = chat_key_rect(row, kb_row_key_count(row) - 1);
  int dx = (p.x - first.origin.x + 1) * (row == 1 ? 144 : 160) /
               (last.origin.x + last.size.w - first.origin.x + 2) +
           (row == 1 ? 8 : 0);
  *x = PBL_MAX(0, PBL_MIN(159, dx));
}

static void prv_trace(ChatApp *app, GPoint p) {
  uint8_t x, y;
  prv_grid_point(p, &x, &y);
  int n = app->points;
  int dx = n ? x - app->xs[n - 1] : 0, dy = n ? y - app->ys[n - 1] : 0;
  // At least a quarter of a key apart. When full, keep the latest, or the word's end would be lost.
  if (!n || dx * dx + dy * dy >= 16) {
    n = PBL_MIN(n, (int)PBL_ARRAY_SIZE(app->xs) - 1);
    app->xs[n] = x;
    app->ys[n] = y;
    app->points = n + 1;
  }
  Key key = prv_key_at(app, p);
  if (!prv_is_letter(app, key))
    return;
  char ch = tolower((uint8_t)prv_key_char(app, key));
  size_t len = strlen(app->trace);
  if (len && app->trace[len - 1] == ch)
    return;
  len = PBL_MIN(len, sizeof(app->trace) - 2);
  app->trace[len] = ch;
  app->trace[len + 1] = 0;
}

// Two letters besides the first make a swipe. Fewer are a finger sliding to the right key.
static bool prv_is_swipe(const char *trace) {
  int others = 0;
  for (int i = 1; *trace && trace[i] && others < 2; i++)
    others += memchr(trace, trace[i], i) == nullptr;
  return others >= 2;
}

static void prv_key_move(ChatApp *app, GPoint p) {
  if (!app->trace[0]) {
    GRect held = grect_inset(chat_key_rect(2, 8), GEdgeInsets(-6));
    if (app->repeat && !grect_contains_point(&held, &p)) {
      prv_release_key(app);
      prv_draw(app);
    }
    return;
  }
  // Fast fingers skip keys between two events.
  GPoint from = app->last;
  int steps = PBL_MAX(abs(p.x - from.x), abs(p.y - from.y)) / 4 + 1;
  for (int i = 1; i <= steps; i++)
    prv_trace(app,
              GPoint(from.x + (p.x - from.x) * i / steps, from.y + (p.y - from.y) * i / steps));
  app->swiping = app->swiping || prv_is_swipe(app->trace);
  GPoint *trail = app->trail;
  if (app->trail_len == PBL_ARRAY_SIZE(app->trail))
    memmove(trail, trail + 1, --app->trail_len * sizeof(*trail));
  trail[app->trail_len++] = p;
  if (app->swiping) {
    app->pressed = NO_KEY;
  } else {
    // Only once it's clearly on another key, as a fingertip rolls.
    GRect held = grect_inset(chat_key_rect(app->pressed.row, app->pressed.index), GEdgeInsets(-3));
    Key key = prv_key_at(app, p);
    if (grect_contains_point(&held, &p) || !prv_key_char(app, key) ||
        (key.row == app->pressed.row && key.index == app->pressed.index))
      return;
    app->pressed = key;
  }
  prv_draw(app);
}

static void prv_repeat_delete(void *context) {
  ChatApp *app = context;
  app->repeat = nullptr;
  if (app->screen != Keyboard || !app->draft[0])
    return;
  if (++app->repeats > 12)
    chat_typing_delete_word(&app->typing);
  else
    chat_typing_delete(&app->typing);
  prv_typed(app);
  app->repeat = app_timer_register(90, prv_repeat_delete, app);
  prv_draw(app);
}

static void prv_key_down(ChatApp *app, GPoint p) {
  prv_release_key(app);
  app->pressed = prv_key_at(app, p);
  app->points = 0;
  app->trace[0] = 0;
  app->trail_len = 0;
  if (prv_is_delete(app->pressed)) {
    if (*app->draft)
      prv_target(app, true);
    chat_typing_delete(&app->typing);
    prv_typed(app);
    app->repeats = 0;
    app->repeat = app_timer_register(450, prv_repeat_delete, app);
  } else if (prv_is_letter(app, app->pressed)) {
    prv_trace(app, p);
    app->trail[app->trail_len++] = p;
  }
  prv_draw(app);
}

static void prv_key_up(ChatApp *app, GPoint p) {
  ChatTyping *t = &app->typing;
  Key key = app->pressed, end = prv_key_at(app, p);
  bool swiped = app->swiping;
  prv_release_key(app);
  if (swiped) {
    prv_cancel(&app->words_request);
    prv_target(app, true);
    chat_typing_swipe(t, app->trace, app->xs, app->ys, app->points);
    prv_ask_words(app, app->trace, t->swipe_start, true);
    return;
  }
  char ch = prv_key_char(app, key);
  if (ch ? !prv_key_char(app, end) : key.row != end.row || key.index != end.index)
    return;
  if (ch || key.row == KEY_SUGGESTION || (key.row == 3 && key.index))
    prv_target(app, true);
  if (ch) {
    uint8_t x, y;
    prv_grid_point(p, &x, &y);
    chat_typing_char(t, ch, x, y);
  } else if (key.row == KEY_SUGGESTION) {
    chat_typing_pick(t, key.index);
  } else if (prv_is_shift(key)) {
    uint64_t now = pbl_uptime_ms();
    chat_typing_shift(t, app->last_shift && now - app->last_shift < 400);
    app->last_shift = now;
    return;
  } else if (key.row == 3 && !key.index) {
    chat_typing_symbols(t);
    return;
  } else if (key.row == 3) {
    prv_send(app);
    // It wasn't sent, but its spaces at the end are gone.
    if (app->screen == Keyboard)
      chat_typing_start(t, app->draft, sizeof(app->draft), app->editing);
    else
      return;
  } else {
    return;
  }
  prv_typed(app);
}

static void prv_draw_keyboard(ChatApp *app, GContext *ctx) {
  int top = chat_key_rect(0, 0).origin.y;
  const char *text = app->draft;
  size_t lo = 0, hi = strlen(text);
  GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
  while (lo < hi) {
    size_t mid = (lo + hi) / 2, start = mid;
    while (((uint8_t)text[start] & 0xc0) == 0x80)
      ++start;
    GSize size = app_graphics_text_layout_get_content_size(
        text + start, font, GRect(0, 0, WIDTH - PBL_IF_ROUND_ELSE(44, 30), 48),
        GTextOverflowModeWordWrap, GTextAlignmentLeft);
    if (size.h > 18)
      lo = mid + 1;
    else
      hi = mid;
  }
  while (((uint8_t)text[lo] & 0xc0) == 0x80)
    ++lo;
  chat_view_input(ctx, top, text + lo);
  const ChatTyping *t = &app->typing;
  Key pressed = app->pressed;
  for (int i = 0; i < t->suggestions; i++)
    chat_view_key(
        ctx, GRect(i * WIDTH / 3 + 2, top - 22, WIDTH / 3 - 3, 20), t->words[i], false,
        (!i && (t->undo || t->swiped)) != (pressed.row == KEY_SUGGESTION && pressed.index == i));
  for (int row = 0; row < 4; row++)
    for (int i = 0; i < kb_row_key_count(row); i++) {
      char label[2];
      bool special = (row == 2 && (!i || i == 8)) || (row == 3 && !i);
      bool accent = (row == 3 && i == 4) || (row == 2 && !i && t->shift && !t->symbols);
      chat_view_key(ctx, chat_key_rect(row, i), chat_key(row, i, t->symbols, t->shift, label),
                    special, accent != (pressed.row == row && pressed.index == i));
    }
  char ch = prv_key_char(app, pressed);
  if (ch && ch != ' ')
    chat_view_key_preview(ctx, chat_key_rect(pressed.row, pressed.index), ch);
  if (app->swiping)
    chat_view_trail(ctx, app->trail, app->trail_len);
}
#endif

static bool prv_has_keyboard(void) {
#ifdef CONFIG_TOUCH
  return touch_service_is_enabled();
#else
  return false;
#endif
}

static GRect prv_compose(ChatApp *app) {
  int w = PBL_IF_ROUND_ELSE(140, WIDTH - 12);
  int h = app->resume ? 32 : chat_view_draft_height(app->draft);
  return GRect((WIDTH - w) / 2, HEIGHT - BOTTOM - h + (app->floating ? 0 : app->offset), w, h);
}

static bool prv_has_compose(ChatApp *app) {
  return (app->current.flags & ChatCanSend) && (!app->depth || app->floating);
}

static int prv_bottom(ChatApp *app) {
#ifdef CONFIG_TOUCH
  if (app->screen == Keyboard)
    return chat_key_rect(0, 0).origin.y - 52;
#endif
  return (app->current.flags & ChatCanSend) ? HEIGHT - BOTTOM - prv_compose(app).size.h - 1
                                            : HEIGHT - BOTTOM;
}

static Outgoing *prv_latest(ChatApp *app) {
  if (!app->depth) {
    for (int i = 0; i < app->num_pending; i++) {
      Outgoing *msg = app->pending[i];
      if (uuid_equal(&msg->target, &app->current.id))
        return msg;
    }
  }
  return nullptr;
}

// The newest send reports its state in the header. Keep earlier results beside their bubbles.
static int prv_outgoing_height(ChatApp *app, Outgoing *msg) {
  return msg->height + (msg == prv_latest(app) ? 0 : PILL_H);
}

// Below the newest message if it's the user's own.
static const char *prv_delivery(ChatApp *app) {
  if (app->depth || !app->num_messages || !(app->messages[0]->flags & ChatOutgoing) ||
      prv_latest(app))
    return nullptr;
  switch (app->messages[0]->flags >> ChatDeliveryShift & 7) {
    case ChatSent:
      return pbl_i18n_get("Sent", app);
    case ChatDelivered:
      return pbl_i18n_get("Delivered", app);
    case ChatSeen:
      return pbl_i18n_get("Seen", app);
    case ChatNotSent:
      return pbl_i18n_get("Not sent", app);
    default:
      return nullptr;
  }
}

// Of everything below the newest message.
static int prv_pending_height(ChatApp *app) {
  if (app->depth)
    return 0;
  if (prv_delivery(app))
    return PILL_H;
  int height = 0;
  for (int i = 0; i < app->num_pending; ++i) {
    if (uuid_equal(&app->pending[i]->target, &app->current.id))
      height += prv_outgoing_height(app, app->pending[i]);
  }
  return height;
}

static GBitmap *prv_avatar(const ChatRow *row) {
  return row->has_avatar
             ? chat_image(&row->id, true, row->hash, 0, GSize(CHAT_AVATAR_R * 2, CHAT_AVATAR_R * 2))
             : nullptr;
}

static void prv_draw_messages(GContext *ctx, int strip, void *context) {
  ChatApp *app = context;
  int y = prv_bottom(app) + app->offset - strip - PBL_IF_ROUND_ELSE(HEADER_H, 0);
  int low = PBL_IF_ROUND_ELSE(0, HEADER_H);
  int high = PBL_IF_ROUND_ELSE(CHAT_WARP_STRIP_ROWS, HEIGHT);
  int edge = PBL_IF_ROUND_ELSE(INSET - 6, INSET);
  for (int i = 0; !app->depth && i < app->num_pending; i++) {
    Outgoing *msg = app->pending[i];
    if (!uuid_equal(&msg->target, &app->current.id))
      continue;
    int height = prv_outgoing_height(app, msg);
    y -= height;
    if (y >= high || y + height < low)
      continue;
    if (height > msg->height)
      chat_view_pill(ctx, y + msg->height, msg->status);
    int w = msg->width;
    int x = WIDTH - edge - w;
    chat_view_bubble(ctx, GRect(x, y, w, msg->height - 5), true,
                     app->focus < 0 && msg == prv_latest(app));
    chat_view_text(ctx, GRect(x + 7, y + 3, w - 14, msg->height - 12), msg->text, true, false);
  }
  const char *delivery = prv_delivery(app);
  if (delivery) {
    y -= PILL_H;
    if (y - 1 < high && y + PILL_H - 1 > low)
      chat_view_pill(ctx, y - 1, delivery);
  }
  for (int i = 0; i < app->num_messages; i++) {
    Message *m = app->messages[i];
    y -= m->height + 5;
    if (y - 2 >= high)
      continue;
    if (y + m->height + 2 < low)
      break;
    bool out = m->flags & ChatOutgoing;
    int w = m->width;
    bool group = !out && !PBL_ROUND && WIDTH > 160 && (app->current.flags & 1);
    int x = out ? WIDTH - edge - w : edge + (group ? 24 : 0);
    chat_view_bubble(ctx, GRect(x, y, w, m->height), out, i == app->focus);
    if (group && *m->sender)
      chat_view_sender(ctx, GPoint(15, y + m->height - 11), m->sender);
    int line = y + (m->photos && !*m->sender ? 2 : 3);
    if (*m->sender) {
      chat_view_text(ctx, GRect(x + 7, line, w - 14, 16), m->sender, out, true);
      line += 16;
    }
    if (*m->quote) {
      chat_view_quote(ctx, GRect(x + 7, line, w - 14, 16), m->quote, out);
      line += 16;
    }
#ifdef CONFIG_PLATFORM_FLINT
    if (m->photos) {
      chat_view_text(ctx, GRect(x + 7, line, w - 14, 24), pbl_i18n_get("Photo", app), out, true);
      line += 24;
    }
#else
    for (int p = 0; p < m->photos; p++) {
      GSize size = m->sizes[p];
      GRect box = GRect(x + (w - size.w) / 2, line, size.w, size.h);
      if (line + size.h > low && line < high) {
        GBitmap *image = chat_image(&m->cursor.id, false, 0, p, size);
        if (image)
          graphics_draw_bitmap_in_rect(ctx, image, &box);
        else
          chat_view_text(ctx, box, pbl_i18n_get("Photo", app), out, true);
      }
      line += size.h + 3;
    }
#endif
    if (*m->text) {
      char preview[PREVIEW + 1];
      int bottom = y + m->height - (*m->reactions ? REACTIONS_H : 0);
      chat_view_text(ctx, GRect(x + 7, line, w - 14, bottom - line - 4), prv_preview(m, preview),
                     out, false);
    }
    if (*m->reactions)
      chat_view_text(ctx, GRect(x + 7, y + m->height - REACTIONS_H, w - 14, 16), m->reactions, out,
                     true);
  }
}

static void prv_draw_thread(ChatApp *app, GContext *ctx) {
  chat_view_network(app->current.icon);
#if PBL_ROUND
  int h = HEIGHT - HEADER_H;
#ifdef CONFIG_TOUCH
  if (app->screen == Keyboard)
    h = prv_bottom(app) + 5 - HEADER_H;
#endif
  int y = prv_bottom(app) + app->offset - HEADER_H;
  ChatWarpItem items[MAX_MESSAGES + PBL_ARRAY_SIZE(app->pending) + 1];
  int n = 0;
  for (int i = 0; !app->depth && i < app->num_pending; i++) {
    Outgoing *m = app->pending[i];
    if (!uuid_equal(&m->target, &app->current.id))
      continue;
    int height = prv_outgoing_height(app, m);
    y -= height;
    items[n++] = (ChatWarpItem){y - 2, y + height - 2};
  }
  if (prv_delivery(app)) {
    y -= PILL_H;
    items[n++] = (ChatWarpItem){y - 1, y + PILL_H - 1};
  }
  for (int i = 0; i < app->num_messages; i++) {
    int height = app->messages[i]->height;
    y -= height + 5;
    items[n++] = (ChatWarpItem){y - 2, y + height + 2};
  }
  for (int i = 0; i < n / 2; i++) {
    ChatWarpItem swap = items[i];
    items[i] = items[n - 1 - i];
    items[n - 1 - i] = swap;
  }
  chat_warp_build(&app->warp, h, HEIGHT / 2 - HEADER_H, WIDTH / 2,
                  WIDTH / 2 - INSET + 6 + CHAT_WARP_BEZEL_GAP, items, n);
  chat_warp_draw(ctx, &app->warp, GRect(0, HEADER_H, WIDTH, h), WIDTH / 2, chat_view_bg(),
                 prv_draw_messages, app);
#else
  prv_draw_messages(ctx, 0, app);
#endif
  if (app->page || (!app->num_messages && !prv_pending_height(app))) {
    const char *text =
        app->page ? pbl_i18n_get("Loading…", app) : pbl_i18n_get("No messages here yet", app);
    chat_view_pill(ctx, app->page ? HEADER_H + 5 : (HEIGHT + HEADER_H) / 2 - 20, text);
  }
  if (app->screen == Thread && prv_has_compose(app)) {
    GRect bar = prv_compose(app);
    if (bar.origin.y < HEIGHT)
      chat_view_compose(ctx, bar, app->resume ? "" : app->draft, app->focus < 0 && !prv_latest(app),
                        app->resume);
  }
}
static GRect prv_cell(ChatApp *app, int i) {
  int col = i % EMOJI_COLS;
  int x = GRID_LEFT + GRID_WIDTH * col / EMOJI_COLS;
  int right = GRID_LEFT + GRID_WIDTH * (col + 1) / EMOJI_COLS;
  return GRect(x, GRID_TOP + i / EMOJI_COLS * EMOJI_H - app->emoji_scroll, right - x, EMOJI_H);
}
static void prv_grid(ChatApp *app, GContext *ctx) {
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_round_rect_by_value(ctx, GRect(0, 0, WIDTH, HEIGHT), 0, GCornerNone);
  if (!PBL_ROUND) {
    graphics_context_set_fill_color(ctx, GColorCobaltBlue);
    graphics_fill_round_rect_by_value(ctx, GRect(0, 0, 14, HEIGHT), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_circle(ctx, GPoint(7, 10), 2);
  }
  uint8_t *pixels = PBL_IF_COLOR_ELSE(
      app_malloc(ACTION_MENU_GLYPH_SCRATCH_SIZE * ACTION_MENU_GLYPH_SCRATCH_SIZE), nullptr);
  for (int i = 0; i < (int)PBL_ARRAY_SIZE(s_emoji); i++) {
    GRect box = prv_cell(app, i);
    if (box.origin.y + EMOJI_H > 0 && box.origin.y < HEIGHT)
      chat_view_emoji(ctx, box, s_emoji[i], i == app->emoji, pixels);
  }
  app_free(pixels);
}

#ifndef CONFIG_PLATFORM_FLINT
static void prv_draw_gifs(ChatApp *app, GContext *ctx) {
  for (int i = 0; i <= app->num_gifs; i++) {
    int y = prv_gif_y(app, i);
    if (y >= HEIGHT || y + GIF_H < HEADER_H)
      continue;
    if (!i) {
      int margin = PBL_IF_ROUND_ELSE(50, INSET + 10);
      GRect box = GRect(margin, y, WIDTH - 2 * margin, 28);
      chat_view_tile(ctx, box, !app->gif);
      chat_view_text(ctx, GRect(box.origin.x + 10, y + 6, box.size.w - 20, 16),
                     pbl_i18n_get("Search GIFs", app), false, true);
      continue;
    }
    Gif *gif = &app->gifs[i - 1];
    GRect box =
        GRect((WIDTH - gif->size.w) / 2, y + (GIF_H - gif->size.h) / 2, gif->size.w, gif->size.h);
    chat_view_tile(ctx, GRect(box.origin.x - 3, box.origin.y - 3, box.size.w + 6, box.size.h + 6),
                   i == app->gif);
    GBitmap *image = chat_image(&gif->id, false, 0, 0, gif->size);
    if (image)
      graphics_draw_bitmap_in_rect(ctx, image, &box);
    else
      chat_view_text(ctx, box, pbl_i18n_get("GIF", app), false, true);
  }
  if (app->gif_request)
    chat_view_pill(ctx, (HEIGHT + HEADER_H) / 2, pbl_i18n_get("Loading…", app));
}
#endif

static void prv_update(Layer *layer, GContext *ctx) {
  ChatApp *app = window_get_user_data(layer_get_window(layer));
  chat_images_begin_frame();
  chat_view_background(ctx, layer_get_bounds_by_value(layer),
                       app->screen == Thread || app->screen == Keyboard);
  const char *title = app->current.title;
  const char *status = app->status ? app->status : app->sync_status;
  if (!status && app->screen == Thread) {
    Outgoing *pending = prv_latest(app);
    if (pending)
      status = pending->status;
  }
  if (!status && app->editing)
    status = pbl_i18n_get("Edit Message", app);
  if (!status && ((*app->draft && !uuid_is_invalid(&app->replying)) ||
                  (app->screen == Keyboard && !uuid_is_invalid(&app->answering))))
    status = pbl_i18n_get("Reply", app);
  if (!app->online)
    status = prv_status(app, ChatDisconnected);
  if (app->full)
    status = pbl_i18n_get("Loading…", app);
  switch (app->screen) {
    case List: {
      title = app->list == Inbox ? pbl_i18n_get("Chat", app) : app->query;
      for (int i = prv_first(app); i < app->count; i++) {
        int y = HEADER_H + prv_list_y(app, i) - app->scroll;
        if (y >= HEIGHT || y + FAV_ROW_H <= PBL_IF_ROUND_ELSE(HEADER_H, 0))
          continue;
        ChatRow scratch;
        ChatRow *row = prv_list_row(app, i, &scratch);
        GBitmap *avatar = prv_avatar(row);
        if (i < 0) {
          int idx = i + app->num_favourites;
          int n = PBL_MIN(FAV_COLS, app->num_favourites - idx / FAV_COLS * FAV_COLS);
          int x = (WIDTH - n * FAV_PITCH + FAV_PITCH) / 2 + idx % FAV_COLS * FAV_PITCH;
          chat_view_favourite(ctx, GPoint(x, y + CHAT_AVATAR_R + 4), FAV_PITCH, row->title, avatar,
                              i == app->selected);
        } else
          chat_view_row(ctx, y, row, i == app->selected, avatar);
      }
      if (!app->count && !app->num_favourites && !status)
        chat_view_hint(ctx, GRect(SIDE, HEIGHT / 2, WIDTH - 2 * SIDE, HEIGHT / 2 - BOTTOM),
                       pbl_i18n_get("No chats yet", app));
      int top = PBL_IF_ROUND_ELSE(0, status ? 0 : -app->scroll);
      if (top > -HEADER_H)
        chat_view_header(ctx, title, status, false, nullptr, top);
      break;
    }
    case Thread:
    case Keyboard:
      prv_draw_thread(app, ctx);
#ifdef CONFIG_TOUCH
      if (app->screen == Keyboard)
        prv_draw_keyboard(app, ctx);
#endif
      chat_view_header(ctx, title, status, true, PBL_ROUND ? nullptr : prv_avatar(&app->current),
                       0);
      break;
    case Emoji:
      prv_grid(app, ctx);
      break;
    case Gifs:
#ifndef CONFIG_PLATFORM_FLINT
      prv_draw_gifs(app, ctx);
      title = *app->gif_query ? app->gif_query : pbl_i18n_get("GIF", app);
      chat_view_header(ctx, title, status, true, nullptr, 0);
#endif
      break;
    case FullText:
      chat_view_full(ctx, app->full_title,
                     app->truncated ? pbl_i18n_get("Message shortened", app) : app->full_time,
                     app->full_text, chat_view_height(app->full_text, WIDTH - 2 * FULL_PAD),
                     app->full_offset);
      break;
  }
  if (app_window_stack_get_top_window() != &app->window)
    return;
  if (app->open_id && app->screen == Thread) {
    chat_ack_open(app->open_id, true);
    app->open_id = 0;
  }
  prv_drawn(app);
}

static void prv_back(ChatApp *app) {
  app->status = nullptr;
  switch (app->screen) {
    case List:
      if (app->search) {
        chat_cancel(app->search);
        app->search = 0;
        break;
      }
      if (app->list == Inbox) {
        app_window_stack_pop(true);
        return;
      }
      if (app->list == SearchResults) {
        memset(app->rows, 0, sizeof(app->rows));
        app->query[0] = 0;
      }
      app->list = Inbox;
      app->selected = app->scroll = app->count = 0;
      prv_inbox(app);
      break;
    case Thread:
      prv_close_thread(app);
      if (app->list != SearchResults)
        prv_inbox(app);
      break;
    case Gifs:
#ifndef CONFIG_PLATFORM_FLINT
      prv_cancel(&app->gif_request);
#endif
      app->screen = Thread;
      break;
    case Emoji:
      app->reacting = false;
      app->screen = Thread;
      break;
    case FullText:
      app_free(app->full_text);
      app->full_text = nullptr;
      app->screen = Thread;
      break;
    default:
      if (app->editing)
        prv_clear_draft(app);
#ifdef CONFIG_TOUCH
      prv_cancel(&app->words_request);
#endif
      app->resume = app->draft[0] != 0;
      app->screen = Thread;
      app->searching = false;
      break;
  }
  prv_draw(app);
}

static void prv_full(ChatApp *app) {
  if (app->focus < 0 || app->focus >= app->num_messages || app->full)
    return;
  Message *m = app->messages[app->focus];
  const char *name = (m->flags & ChatOutgoing) ? pbl_i18n_get("You", app)
                     : *m->sender              ? m->sender
                                               : app->current.title;
  prv_string(app->full_title, sizeof(app->full_title), name);
  prv_time(m->cursor.time, app->full_time, sizeof(app->full_time));
  if ((m->flags & ChatTruncated) && app->online) {
    int id = chat_request(&(ChatRequest){
      .command = ChatGetFullText,
      .target = app->current.id,
      .message = m->cursor.id
    });
    if (id > 0)
      app->full = id;
    else
      app->status = prv_status(app, ChatFailed);
  } else if (*m->text) {
    app->full_text = app_malloc(strlen(m->text) + 1);
    if (app->full_text) {
      app->truncated = m->flags & ChatTruncated;
      strcpy(app->full_text, m->text);
      app->full_offset = 0;
      app->screen = FullText;
    } else
      app->status = prv_status(app, ChatFailed);
  }
}

static void prv_contact(const Uuid *id, const char *name, void *context) {
  ChatApp *app = context;
  ChatRow row = {.id = *id, .favourite = true, .flags = ChatCanSend, .icon = 1};
  prv_string(row.title, sizeof(row.title), name);
  if (app->list == SearchResults)
    prv_back(app);
  for (int i = 0; i < app->count; i++) {
    if (app->rows[i].has_contact && uuid_equal(id, &app->rows[i].contact)) {
      row = app->rows[i];
      break;
    }
  }
  prv_open(app, &row);
  prv_draw(app);
}

static void prv_menu(ChatApp *app, Menu menu);
static void prv_select(ChatApp *app);
static void prv_bottom_now(ChatApp *app) {
  if (app->depth) {
    if (app->page)
      chat_cancel(app->page);
    app->page = 0;
    app->depth = 0;
    while (app->num_messages)
      prv_remove(app, 0);
    app->more = true;
    prv_sync(app);
    if (!app->num_messages)
      prv_page(app);
  }
  app->focus = -1;
  app->offset = 0;
  app->floating = false;
}
static void prv_edit(ChatApp *app) {
  for (int i = 0; i < app->num_messages; i++) {
    if (!uuid_equal(&app->messages[i]->cursor.id, &app->subject))
      continue;
    prv_string(app->draft, sizeof(app->draft), app->messages[i]->text);
    app->editing = true;
    app->resume = false;
#ifdef CONFIG_TOUCH
    if (prv_has_keyboard()) {
      prv_bottom_now(app);
      prv_keyboard(app);
      return;
    }
#endif
    app->draft[0] = 0;
    prv_dictate(app);
    return;
  }
}
static void prv_pick(ActionMenu *menu, const ActionMenuItem *item, void *context) {
  ChatApp *app = context;
  app->action = (Action)(uintptr_t)action_menu_item_get_action_data(item);
  if (app->action == DoCanned || app->action == DoGlyph || app->action == DoReactGlyph)
    prv_string(app->choice, sizeof(app->choice), action_menu_item_get_label(item));
}

// Start another window only after the native menu has left the stack.
static void prv_menu_closed(ActionMenu *menu, const ActionMenuItem *item, void *context) {
  ChatApp *app = context;
  Action action = app->action;
  app->action = DoNothing;
  app->menu = nullptr;
  action_menu_hierarchy_destroy(app->root, nullptr, nullptr);
  app->root = nullptr;
  switch (action) {
    case DoContacts:
      if (app->picker)
        send_text_close_contacts(app->picker);
      app->picker = send_text_open_contacts(true, prv_contact, app);
      break;
    case DoSearch:
      app->searching = true;
      app->query[0] = 0;
      prv_dictate(app);
      break;
    case DoInbox:
      prv_back(app);
      return;
    case DoOpen:
      prv_select(app);
      return;
    case DoVoice:
      prv_dictate(app);
      break;
    case DoCanned:
      prv_menu(app, MenuConfirm);
      break;
    case DoReactGlyph:
      prv_act(app, ChatReact, &app->current.id, &app->subject, app->choice);
      break;
    case DoReact:
      app->reacting = true;
      app->screen = Emoji;
      app->emoji = app->emoji_scroll = 0;
      break;
    case DoEdit:
      prv_edit(app);
      break;
    case DoDelete:
      prv_act(app, ChatDelete, &app->current.id, &app->subject, nullptr);
      break;
    case DoArchive: {
      Uuid chat = app->screen == List ? app->subject : app->current.id;
      if (app->screen != List)
        prv_back(app);
      prv_act(app, ChatArchive, &chat, &(Uuid){}, nullptr);
      break;
    }
    case DoMarkRead:
    case DoMarkUnread:
      prv_act(app, action == DoMarkRead ? ChatMarkRead : ChatMarkUnread, &app->subject, &(Uuid){},
              nullptr);
      break;
    case DoGif:
#ifndef CONFIG_PLATFORM_FLINT
      prv_find_gifs(app, "");
#endif
      break;
    case DoGlyph:
    case DoConfirm:
      prv_target(app, false);
      app->editing = false;
      prv_string(app->draft, sizeof(app->draft), app->choice);
      app->resume = false;
      prv_send(app);
      break;
    case DoSend:
      prv_send(app);
      break;
    case DoEmoji:
      app->reacting = false;
      app->screen = Emoji;
      app->emoji = app->emoji_scroll = 0;
      break;
    case DoType:
#ifdef CONFIG_TOUCH
      prv_bottom_now(app);
      prv_keyboard(app);
#endif
      break;
    case DoBottom:
      prv_bottom_now(app);
      break;
    case DoFull:
      prv_full(app);
      break;
    case DoWallpaper:
      chat_view_wallpaper(++app->wallpaper);
      break;
    case DoNothing:
      app->looking = true;
      return;
    case DoDismiss:
      return;
  }
  prv_look(app);
}
static void prv_action(ActionMenuLevel *level, const char *label, Action action) {
  action_menu_level_add_action(level, label, prv_pick, (void *)(uintptr_t)action);
}
static void prv_child(ActionMenuLevel *parent, ActionMenuLevel *child, const char *title) {
  if (child && !action_menu_level_add_child(parent, child, title))
    action_menu_hierarchy_destroy(child, nullptr, nullptr);
}
static void prv_emoji_level(ActionMenuLevel *parent, const char *title, Action action) {
  ActionMenuLevel *emoji = action_menu_level_create(PBL_ARRAY_SIZE(s_emoji));
  if (!emoji)
    return;
  action_menu_level_set_display_mode(emoji, ActionMenuLevelDisplayModeThin);
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(s_emoji); i++)
    prv_action(emoji, s_emoji[i], action);
  prv_child(parent, emoji, title);
}
static void prv_compose_actions(ChatApp *app, ActionMenuLevel *level, bool reply) {
  prv_action(level, reply ? pbl_i18n_get("Dictate Reply", app) : pbl_i18n_get("Voice", app),
             DoVoice);
  int count = app->canned ? pbl_string_list_count(app->canned) : 0;
  ActionMenuLevel *canned = action_menu_level_create(PBL_MAX(1, count));
  if (!count)
    prv_action(canned, pbl_i18n_get("No canned messages", app), DoNothing);
  for (int i = 0; i < count; i++)
    prv_action(canned, pbl_string_list_get_at(app->canned, i), DoCanned);
  prv_child(level, canned, pbl_i18n_get("Canned Message", app));
  if (prv_has_keyboard()) {
    prv_action(level, pbl_i18n_get("Emoji", app), DoEmoji);
    prv_action(level, reply ? pbl_i18n_get("Type Reply", app) : pbl_i18n_get("Keyboard", app),
               DoType);
  } else {
    prv_emoji_level(level, pbl_i18n_get("Emoji", app), DoGlyph);
  }
#ifndef CONFIG_PLATFORM_FLINT
  if (prv_can(&app->current, ChatSendGif))
    prv_action(level, pbl_i18n_get("GIF", app), DoGif);
#endif
}
// Actions on a message that is already in the chat.
static void prv_message_actions(ChatApp *app, ActionMenuLevel *root, const Message *m) {
  // Turning to another message abandons an edit.
  if (app->editing)
    prv_clear_draft(app);
  if (!(app->current.flags & ChatCanSend))
    return;
  app->subject = m->cursor.id;
  if (prv_can(&app->current, ChatReact)) {
    if (prv_has_keyboard())
      prv_action(root, pbl_i18n_get("React", app), DoReact);
    else
      prv_emoji_level(root, pbl_i18n_get("React", app), DoReactGlyph);
  }
  if (!(m->flags & ChatOutgoing))
    return;
  // An edit replaces the whole text, so the watch must have it.
  if (prv_can(&app->current, ChatEdit) && *m->text && !m->photos && !(m->flags & ChatTruncated))
    prv_action(root, pbl_i18n_get("Edit Message", app), DoEdit);
  if (prv_can(&app->current, ChatDelete)) {
    ActionMenuLevel *confirm = action_menu_level_create(2);
    if (confirm) {
      prv_action(confirm, pbl_i18n_get("Delete for Everyone", app), DoDelete);
      prv_action(confirm, pbl_i18n_get("Cancel", app), DoNothing);
      prv_child(root, confirm, pbl_i18n_get("Delete", app));
    }
  }
}
static void prv_menu(ChatApp *app, Menu menu) {
  if (app->menu)
    return;
  prv_stop_gesture(app);
  ActionMenuLevel *root = action_menu_level_create(12);
  if (!root)
    return;
  app->root = root;
  if (menu == MenuInbox) {
    prv_action(root, pbl_i18n_get("Send Message", app), DoContacts);
    prv_action(root, pbl_i18n_get("Search", app), DoSearch);
    if (app->list == SearchResults)
      prv_action(root, pbl_i18n_get("Show Inbox", app), DoInbox);
  } else if (menu == MenuChat) {
    prv_action(root, pbl_i18n_get("Open Chat", app), DoOpen);
    ChatRow scratch;
    const ChatRow *chat = prv_list_row(app, app->selected, &scratch);
    app->subject = chat->id;
    if (chat->unread && prv_can(chat, ChatMarkRead))
      prv_action(root, pbl_i18n_get("Mark as Read", app), DoMarkRead);
    if (!chat->unread && prv_can(chat, ChatMarkUnread))
      prv_action(root, pbl_i18n_get("Mark as Unread", app), DoMarkUnread);
    if (app->selected >= 0 && prv_can(chat, ChatArchive))
      prv_action(root, pbl_i18n_get("Archive", app), DoArchive);
  } else if (menu == MenuConfirm) {
    prv_action(root, pbl_i18n_get("Send", app), DoConfirm);
    prv_action(root, pbl_i18n_get("Cancel", app), DoNothing);
  } else {
    bool send = app->current.flags & ChatCanSend;
    if (app->focus >= 0 && app->focus < app->num_messages) {
      Message *m = app->messages[app->focus];
      if (send) {
        ActionMenuLevel *reply = action_menu_level_create(5);
        if (reply) {
          prv_compose_actions(app, reply, true);
          prv_child(root, reply, pbl_i18n_get("Reply", app));
        }
      }
      prv_message_actions(app, root, m);
      if ((m->flags & ChatTruncated) || strlen(m->text) > PREVIEW)
        prv_action(root, pbl_i18n_get("View Full Message", app), DoFull);
    } else if (send) {
      if (*app->draft && !app->resume) {
        prv_action(root, pbl_i18n_get("Send", app), DoSend);
        prv_action(root, pbl_i18n_get("Retry Voice", app), DoVoice);
        if (prv_has_keyboard())
          prv_action(root, pbl_i18n_get("Edit", app), DoType);
      }
      prv_compose_actions(app, root, false);
    }
    prv_action(root, pbl_i18n_get("Go to Bottom", app), DoBottom);
    if (PBL_COLOR && app->focus < 0)
      prv_action(root, pbl_i18n_get("Wallpaper", app), DoWallpaper);
    if (app->focus < 0 && prv_can(&app->current, ChatArchive))
      prv_action(root, pbl_i18n_get("Archive", app), DoArchive);
    prv_aim(app);
  }
  ActionMenuConfig config = {
    .root_level = root,
    .context = app,
    .colors =
        {.background = PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack), .foreground = GColorWhite},
    .did_close = prv_menu_closed,
    .align = ActionMenuAlignCenter
  };
  app->menu = app_action_menu_open(&config);
  if (!app->menu) {
    action_menu_hierarchy_destroy(root, nullptr, nullptr);
    app->root = nullptr;
  }
}

static void prv_select(ChatApp *app) {
  switch (app->screen) {
    case List:
      if (app->search) {
        chat_cancel(app->search);
        app->search = 0;
        app->status = nullptr;
      }
      if (app->wait_timer) {
        app_timer_cancel(app->wait_timer);
        app->wait_timer = nullptr;
      }

      if (app->selected >= prv_first(app) && app->selected < app->count) {
        ChatRow scratch;
        prv_open(app, prv_list_row(app, app->selected, &scratch));
      } else
        prv_menu(app, MenuInbox);
      break;
    case Thread:
      prv_menu(app, MenuCompose);
      break;
    case Gifs:
#ifndef CONFIG_PLATFORM_FLINT
      if (!app->gif) {
        prv_dictate(app);
      } else {
        app->screen = Thread;
        prv_act(app, ChatSendGif, &app->current.id, &app->gifs[app->gif - 1].id, nullptr);
      }
#endif
      break;
    case Emoji:
      if (app->reacting) {
        app->reacting = false;
        app->screen = Thread;
        prv_act(app, ChatReact, &app->current.id, &app->subject, s_emoji[app->emoji]);
        break;
      }
      app->editing = false;
      prv_target(app, false);
      prv_string(app->draft, sizeof(app->draft), s_emoji[app->emoji]);
      app->screen = Thread;
      app->resume = false;
      prv_send(app);
      break;
    case Keyboard:
      prv_target(app, true);
      prv_send(app);
      break;
    case FullText:
      prv_back(app);
      return;
  }
  prv_draw(app);
}

// Shows or hides the floating message bar after scrolling this far one way. Down is positive.
#define FLOAT_TRIGGER 20
static void prv_float(ChatApp *app, int delta) {
  if (delta && (delta > 0) != (app->float_run > 0))
    app->float_run = 0;
  app->float_run += delta;
  if (abs(app->float_run) >= FLOAT_TRIGGER)
    app->floating = app->float_run > 0;
}

static void prv_scroll(ChatApp *app, int delta) {
  if (app->screen == Thread) {
    int before = app->offset;
    int range = prv_distance(app, app->num_messages) + prv_pending_height(app) - prv_bottom(app) +
                HEADER_H + 6;
    app->offset = PBL_MAX(0, PBL_MIN(app->offset - delta, range));
    prv_float(app, before - app->offset);
    // It scrolls with the chat again.
    if (!app->offset && !app->depth)
      app->floating = false;
    if (app->offset >= range - 10 && delta < 0)
      prv_page(app);
    if (!app->offset && delta > 0)
      prv_newer(app);
  } else if (app->screen == Emoji) {
    int rows = (PBL_ARRAY_SIZE(s_emoji) + EMOJI_COLS - 1) / EMOJI_COLS;
    int range = rows * EMOJI_H - HEIGHT + 2 * GRID_TOP;
    app->emoji_scroll = PBL_MAX(0, PBL_MIN(app->emoji_scroll + delta, range));
#ifndef CONFIG_PLATFORM_FLINT
  } else if (app->screen == Gifs) {
    app->gif_scroll = PBL_MAX(0, PBL_MIN(app->gif_scroll + delta, prv_gif_range(app)));
#endif
  } else if (app->screen == FullText) {
    int range = chat_view_height(app->full_text, WIDTH - 2 * FULL_PAD) - HEIGHT + FULL_HEADER_H +
                32 + PBL_IF_ROUND_ELSE(30, 0);
    app->full_offset = PBL_MAX(0, PBL_MIN(app->full_offset + delta, range));
  } else if (app->screen == List) {
    int range = prv_list_y(app, app->count) + HEADER_H - HEIGHT;
    app->scroll = PBL_MAX(0, PBL_MIN(app->scroll + delta, range));
  }
  prv_draw(app);
}

static void prv_click(ClickRecognizerRef recognizer, void *context) {
  ChatApp *app = context;
  prv_stop_gesture(app);
  prv_look(app);
  ButtonId button = click_recognizer_get_button_id(recognizer);
  if (button == BUTTON_ID_BACK) {
    prv_back(app);
    return;
  }
  if (button == BUTTON_ID_SELECT) {
    prv_select(app);
    return;
  }
  int step = button == BUTTON_ID_UP ? -1 : 1;
  if (app->screen == List) {
    if (step < 0 && app->selected == prv_first(app)) {
      if (!click_recognizer_is_repeating(recognizer)) {
        if (!PBL_ROUND && app->scroll > 0) {
          app->reveal = true;
          app->scroll = 0;
        } else
          prv_menu(app, MenuInbox);
      }
    } else {
      app->selected = PBL_MAX(prv_first(app), PBL_MIN(app->count - 1, app->selected + step));
      if (app->selected >= 0)
        app->reveal = false;
      prv_align_list(app);
    }
  } else if (app->screen == Emoji) {
    app->emoji = PBL_MAX(0, PBL_MIN((int)PBL_ARRAY_SIZE(s_emoji) - 1, app->emoji + step));
    int pos = prv_cell(app, app->emoji).origin.y;
    int margin = PBL_IF_ROUND_ELSE(HEIGHT / 3, 4);
    if (pos < margin)
      prv_scroll(app, pos - margin);
    else if (pos + EMOJI_H > HEIGHT - margin)
      prv_scroll(app, pos + EMOJI_H - HEIGHT + margin);
#ifndef CONFIG_PLATFORM_FLINT
  } else if (app->screen == Gifs) {
    app->gif = PBL_MAX(0, PBL_MIN(app->num_gifs, app->gif + step));
    prv_align_gifs(app);
#endif
  } else if (app->screen == Thread) {
    prv_cancel_full(app);
    prv_float(app, step * FLOAT_TRIGGER);
    int h = prv_bottom(app) - HEADER_H;
    int half = PBL_MAX(1, h / 2);
    int focus = app->focus;
    if (focus >= 0 && focus < app->num_messages) {
      int bottom = prv_distance(app, focus) + prv_pending_height(app);
      int top = bottom + app->messages[focus]->height + 11 - h;
      if (step < 0 && app->offset < top) {
        prv_scroll(app, -PBL_MIN(half, top - app->offset));
        return;
      }
      if (step > 0 && app->offset > bottom) {
        prv_scroll(app, PBL_MIN(half, app->offset - bottom));
        return;
      }
    }
    focus -= step;
    if (focus >= app->num_messages) {
      prv_scroll(app, -half);
      return;
    }
    if (focus < 0 && app->depth) {
      prv_newer(app);
      return;
    }
    if (focus < 0) {
      if (app->current.flags & ChatCanSend)
        app->focus = -1;
      app->offset = 0;
      app->floating = false;
    } else {
      app->focus = focus;
      int bottom = prv_distance(app, focus) + prv_pending_height(app);
      int top = bottom + app->messages[focus]->height + 11 - h;
      int target = step < 0 ? PBL_MAX(top, app->offset) : PBL_MIN(bottom, app->offset);
      // Fit a short bubble in one click even on the smallest display.
      int limit = app->messages[focus]->height + 5 <= h ? h : half;
      prv_scroll(app, PBL_MAX(-limit, PBL_MIN(limit, app->offset - target)));
    }
  } else
    prv_scroll(app, step * 30);
  prv_draw(app);
}

static void prv_long_select(ClickRecognizerRef recognizer, void *context) {
  ChatApp *app = context;
  prv_look(app);
  if (app->screen == List)
    prv_menu(app, app->count ? MenuChat : MenuInbox);
  else if (app->screen == Thread)
    prv_menu(app, MenuCompose);
}
static void prv_click_config(void *context) {
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, prv_long_select, nullptr);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_click);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_click);
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 200, prv_click);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 200, prv_click);
}

#ifdef CONFIG_TOUCH
static void prv_tap_menu(void *context) {
  ChatApp *app = context;
  app->tap_menu = nullptr;
  if (app->screen == Thread && app->focus >= 0 && app->focus < app->num_messages &&
      uuid_equal(&app->tapped, &app->messages[app->focus]->cursor.id) &&
      app_window_stack_get_top_window() == &app->window)
    prv_menu(app, MenuCompose);
}

static void prv_follow_scroll(ChatApp *app) {
  if (app->screen == Thread) {
    int center = prv_bottom(app) + app->offset - (HEIGHT + HEADER_H) / 2 - prv_pending_height(app);
    app->focus = -1;
    if (app->offset || app->depth || !(app->current.flags & ChatCanSend)) {
      int best = INT_MAX;
      for (int i = 0; i < app->num_messages; ++i) {
        int h = app->messages[i]->height;
        int d = abs(center - 5 - h / 2);
        if (d < best) {
          app->focus = i;
          best = d;
        }
        center -= h + 5;
      }
    }
  } else if (app->screen == List && app->count) {
    int y = app->scroll + (HEIGHT - HEADER_H) / 2 - prv_list_y(app, 0);
    app->selected = PBL_MAX(0, PBL_MIN(app->count - 1, y / CHAT_ROW_H));
    if (!app->scroll)
      app->selected = 0;
  }
  prv_look(app);
}

// Measure a throw over the last 120 ms so a repeated sample at lift-off
// doesn't stop a moving list. Velocity is in sixteenths of a pixel per frame.
static void prv_track(ChatApp *app, int y) {
  if (app->samples == PBL_ARRAY_SIZE(app->path)) {
    --app->samples;
    memmove(app->path, app->path + 1, app->samples * sizeof(*app->path));
  }
  app->path[app->samples].ms = pbl_uptime_ms();
  app->path[app->samples++].y = y;
}

static void prv_coast(void *context) {
  ChatApp *app = context;
  app->fling = nullptr;
  if (app_window_stack_get_top_window() != &app->window)
    return;
  int before = app->offset + app->scroll;
  prv_scroll(app, app->velocity / 16);
  app->velocity = app->velocity * 57 / 64;
  if (before != app->offset + app->scroll && abs(app->velocity) >= 16)
    app->fling = app_timer_register(30, prv_coast, app);
  if (!app->fling)
    prv_follow_scroll(app);
}

static void prv_release(ChatApp *app) {
  if (app->screen != Thread && app->screen != List)
    return;
  int last = app->samples - 1;
  uint32_t now = pbl_uptime_ms();
  if (last > 0 && now - app->path[last].ms <= 120) {
    int i = last - 1;
    while (i > 0 && now - app->path[i - 1].ms <= 120)
      --i;
    int dt = PBL_MAX(10, (int)(now - app->path[i].ms));
    int v = (app->path[i].y - app->path[last].y) * 16 * 30 / dt;
    app->velocity = PBL_MAX(-108 * 16, PBL_MIN(108 * 16, v));
    if (abs(app->velocity) >= 4 * 16)
      app->fling = app_timer_register(30, prv_coast, app);
  }
  if (!app->fling)
    prv_follow_scroll(app);
}

// Under a notification, the finger's lift never arrives.
static void prv_focus(void *data, void *context) {
  ChatApp *app = context;
  if (data || !app->touching)
    return;
  prv_stop_gesture(app);
  prv_draw(app);
}

static void prv_touch(const TouchEvent *event, void *context) {
  ChatApp *app = context;
  if (event->non_navigational || app_window_stack_get_top_window() != &app->window) {
    if (app->touching) {
      prv_stop_gesture(app);
      prv_draw(app);
    }
    return;
  }
  GPoint p = GPoint(event->x, event->y);
  if (event->type == TouchEvent_Touchdown) {
    if (app->fling) {
      app_timer_cancel(app->fling);
      app->fling = nullptr;
      prv_follow_scroll(app);
    }
    prv_look(app);
    app->touching = true;
    app->samples = 0;
    prv_track(app, p.y);
    app->down_at = pbl_uptime_ms();
    app->last = app->start = p;
    app->dragged = false;
    if (app->screen == Keyboard)
      prv_key_down(app, p);
    return;
  }
  if (!app->touching)
    return;
  if (event->type == TouchEvent_PositionUpdate) {
    if (app->screen == Keyboard) {
      prv_key_move(app, p);
      app->last = p;
      return;
    }
    if (abs(p.y - app->start.y) > 6)
      app->dragged = true;
    if (app->dragged) {
      if (app->tap_menu) {
        app_timer_cancel(app->tap_menu);
        app->tap_menu = nullptr;
      }
      if (app->screen == Thread)
        prv_cancel_full(app);
      prv_track(app, p.y);
      prv_scroll(app, app->last.y - p.y);
    }
    app->last = p;
    return;
  }
  if (event->type != TouchEvent_Liftoff)
    return;
  app->touching = false;
  prv_look(app);
  p = app->last;
  if (app->screen == Keyboard) {
    if (app->start.y < chat_key_rect(0, 0).origin.y - 52)
      prv_back(app);
    else
      prv_key_up(app, p);
    prv_draw(app);
    return;
  }
  int dx = p.x - app->start.x;
  if (dx > 50 && abs(p.y - app->start.y) < dx / 2) {
    prv_stop_gesture(app);
    prv_back(app);
    return;
  }
  if (app->dragged) {
    prv_release(app);
    return;
  }
  if (abs(dx) > 6)
    return;
  bool pending_tap = app->tap_menu != nullptr;
  prv_stop_gesture(app);
  bool held = pbl_uptime_ms() - app->down_at >= 500;
  if (app->screen == List) {
    int y = p.y + app->scroll - HEADER_H;
    if (y < 0 || (PBL_ROUND && p.y < HEADER_H)) {
      prv_menu(app, MenuInbox);
      return;
    }
    int idx;
    if (y < prv_list_y(app, 0)) {
      int start = y / FAV_ROW_H * FAV_COLS;
      int n = PBL_MIN(FAV_COLS, app->num_favourites - start);
      int x = p.x - (WIDTH - n * FAV_PITCH) / 2;
      if (x < 0 || x >= FAV_PITCH * n)
        return;
      idx = start + x / FAV_PITCH - app->num_favourites;
    } else
      idx = (y - prv_list_y(app, 0)) / CHAT_ROW_H;
    if (idx >= app->count || idx < prv_first(app))
      return;
    app->selected = idx;
    if (held) {
      prv_menu(app, MenuChat);
      return;
    }
  } else if (app->screen == Emoji) {
    for (int i = 0; i < (int)PBL_ARRAY_SIZE(s_emoji); i++) {
      GRect box = prv_cell(app, i);
      if (grect_contains_point(&box, &p)) {
        app->emoji = i;
        prv_select(app);
        return;
      }
    }
    return;
  } else if (p.y < HEADER_H) {
    prv_back(app);
    return;
  } else if (app->screen == Gifs) {
#ifndef CONFIG_PLATFORM_FLINT
    for (int i = 0; i <= app->num_gifs; i++) {
      int y = prv_gif_y(app, i);
      if (p.y >= y && p.y < y + (i ? GIF_H : 28)) {
        app->gif = i;
        prv_select(app);
        break;
      }
    }
#endif
    return;
  } else if (app->screen == Thread) {
    prv_cancel_full(app);
    GRect compose = prv_compose(app);
    if (prv_has_compose(app) && p.y >= compose.origin.y - 5) {
      app->focus = -1;
      prv_aim(app);
      prv_target(app, true);
      if (p.x >= compose.origin.x + compose.size.w - 32 &&
          p.y >= compose.origin.y + compose.size.h - 40) {
        if (*app->draft && !app->resume)
          prv_send(app);
        else
          prv_dictate(app);
      } else
        prv_keyboard(app);
      prv_draw(app);
      return;
    }
#if PBL_ROUND
    int row = p.y - HEADER_H;
    if (row >= 0 && row < app->warp.rows)
      p.y = HEADER_H + (app->warp.src_y[row] >> 8);
#endif
    int y = prv_bottom(app) + app->offset - prv_pending_height(app);
    for (int i = 0; i < app->num_messages; i++) {
      y -= app->messages[i]->height + 5;
      if (p.y >= y && p.y < y + app->messages[i]->height) {
        Message *m = app->messages[i];
        bool twice = pending_tap && app->focus == i && uuid_equal(&app->tapped, &m->cursor.id);
        app->focus = i;
        if (twice)
          prv_full(app);
        else if (!held && ((m->flags & ChatTruncated) || strlen(m->text) > PREVIEW)) {
          app->tapped = m->cursor.id;
          app->tap_menu = app_timer_register(300, prv_tap_menu, app);
          if (!app->tap_menu)
            prv_menu(app, MenuCompose);
        } else
          prv_menu(app, MenuCompose);
        prv_draw(app);
        return;
      }
    }
    if (p.y < y)
      prv_page(app);
    return;
  }
  prv_select(app);
}
#endif

Window *chat_app_open(bool animated) {
  ChatApp *app = app_zalloc(sizeof(*app));
  if (!app)
    return nullptr;
  window_init(&app->window, WINDOW_NAME("Chat"));
  window_set_user_data(&app->window, app);
  window_set_click_config_provider_with_context(&app->window, prv_click_config, app);
  layer_set_update_proc(&app->window.layer, prv_update);
  chat_view_init();
  chat_images_init(&app->window.layer);
  prv_canned(app);
  app->changes =
      (struct pbl_wire_subscriber){.chan = &blob_db_chan, .fn = prv_changed, .context = app};
  app->events = (struct pbl_wire_subscriber){.chan = &chat_chan, .fn = prv_events, .context = app};
  pbl_wire_subscribe(&app->changes);
  pbl_wire_subscribe(&app->events);
  app->online = chat_connected();
  app->sync_status =
      app->online ? pbl_i18n_get("Updating", app) : prv_status(app, ChatDisconnected);
  prv_inbox(app);
  app->selected = app->count ? 0 : prv_first(app);
  prv_align_list(app);
  chat_start();
  app_window_stack_push(&app->window, animated);
  prv_events(nullptr, app);
#ifdef CONFIG_TOUCH
  kb_words_init();
  touch_service_subscribe(prv_touch, app);
  app->app_focus = (struct pbl_wire_subscriber){
    .chan = &app_will_focus_chan,
    .fn = prv_focus,
    .context = app,
  };
  pbl_wire_subscribe(&app->app_focus);
#endif
  return &app->window;
}

void chat_app_close(Window *window) {
  ChatApp *app = window_get_user_data(window);
#ifdef CONFIG_TOUCH
  touch_service_unsubscribe();
  pbl_wire_unsubscribe(&app->app_focus);
  kb_words_deinit();
#endif
  pbl_wire_unsubscribe(&app->events);
  pbl_wire_unsubscribe(&app->changes);
  if (app->reload_timer)
    app_timer_cancel(app->reload_timer);
  prv_close_thread(app);
  if (app->picker)
    send_text_close_contacts(app->picker);
  if (app->voice)
    dictation_session_destroy(app->voice);
  while (app->num_pending)
    prv_drop_pending(app, app->num_pending - 1);
  chat_stop();
  chat_images_deinit();
  chat_view_deinit();
  ios_notif_pref_db_free_prefs(app->prefs);
  pbl_i18n_free_all(app);
  app_free(app);
}
