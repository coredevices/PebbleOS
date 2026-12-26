/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "chat_ds.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <pbl/kernel/time.h>
#include <pbl/pp/session.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/chat_db.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pbl/services/chat/chat_service.h>
#include <pebble/services/clock.h>
#include <pebble/services/notifications/notification_constants.h>
#include <pebble/services/timeline/attribute.h>
#include <pbl/util/string_list.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/pbl_std/pbl_std.h>

#include <pebble/apps/system/chat/chat_keys.h>

#define MAX_CHATS 20
#define AVATAR_REQUESTS MAX_CHATS  // every listed chat, as the watchapp got
#define AVATAR_FIRST_DELAY_MS 500  // after the chat a notification opened has been asked for
#define AVATAR_GAP_MS 250
#define AVATAR_MAX_AGE_S (7 * 24 * 60 * 60)
#define MAX_ROWS 32
#define WINDOW_ROWS 9
#define OUT_SIZE 700
#define IN_SIZE 1400
#define CHANGE_DELAY_MS 300
// Opened from a notification before the phone sent that chat: open it when it arrives, this long
#define HINT_WAIT_MS 30000
#define STALE_SECS (5 * 60)

// Field limits of the watchapp's phone side (chat/pbw/src/pkjs/index.js), which the UI expects.
#define MAX_ID_BYTES 23
#define MAX_TITLE_BYTES 47
#define MAX_PREVIEW_BYTES 71
#define MAX_SENDER_BYTES 35
#define MAX_TEXT_BYTES 460
#define MAX_REACTIONS_BYTES 63
#define MAX_REPLY_BYTES 95
#define MAX_META_BYTES 47

#define CHAT_KEY_HEX_LEN (CHAT_DB_CHAT_KEY_LEN * 2)

typedef enum {
  ModeInitial = 0,
  ModeOlder = 1,
  ModeNewer = 2,
} StreamMode;

typedef struct {
  uint8_t key[1 + CHAT_DB_CHAT_KEY_LEN + CHAT_DB_MESSAGE_KEY_LEN];
  uint8_t key_len;
  uint32_t time;
} RowRef;

// The newest rows the phone rewrites in place: a status, a reaction, an edit
#define TAIL_ROWS 10

typedef struct {
  uint8_t key[sizeof(((RowRef *)0)->key)];
  uint8_t key_len;
  uint32_t hash;
} ShownRow;

static struct {
  AppMessageInboxReceived inbox_received;
  AppMessageOutboxSent outbox_sent;
  AppMessageOutboxFailed outbox_failed;

  DictionaryIterator out_iter;
  uint8_t out[OUT_SIZE];
  bool out_busy;

  uint8_t in[IN_SIZE];

  struct pbl_wire_subscriber blob_db_subscriber;
  AppTimer *change_timer;

  bool chat_open;
  bool chats_stale;  // chat_db changed while a chat was open: the list wasn't redelivered
  bool reset_asked;  // reset_db sent this launch
  uint8_t open_chat[CHAT_DB_CHAT_KEY_LEN];
  uint32_t newest_shown;
  ShownRow tail[TAIL_ROWS];
  int tail_count;
  int transfer_seq;

  ChatLaunchHint hint;  // the notification the app was opened from, until its chat opens
  bool has_hint;
  AppTimer *hint_timer;

  // Chat pictures: asked for one at a time, each chat once per launch
  AppTimer *avatar_timer;
  uint8_t avatar_queue[AVATAR_REQUESTS][CHAT_DB_CHAT_KEY_LEN];
  int avatar_queue_len;
  int avatar_queue_next;
  uint8_t avatar_asked[AVATAR_REQUESTS][CHAT_DB_CHAT_KEY_LEN];
  int avatar_asked_count;
} s_ds;

////////////////////////////
// Strings
////////////////////////////

// Copy at most max_bytes of s into out (NUL terminated) without splitting a UTF-8 sequence.
static void prv_copy_str(char *out, const char *s, size_t len, size_t max_bytes) {
  if (len > max_bytes) {
    len = max_bytes;
    while (len > 0 && ((uint8_t)s[len] & 0xC0) == 0x80) {
      len--;
    }
  }
  memcpy(out, s, len);
  out[len] = '\0';
}

static void prv_write_str(DictionaryIterator *iter, uint32_t key, ChatDbStr str, size_t max_bytes) {
  char buf[MAX_TEXT_BYTES + 1];
  prv_copy_str(buf, str.str ? str.str : "", str.len, max_bytes);
  dict_write_cstring(iter, key, buf);
}

static void prv_hex(char *out, const uint8_t *bytes, size_t len) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[i * 2] = digits[bytes[i] >> 4];
    out[i * 2 + 1] = digits[bytes[i] & 0xF];
  }
  out[len * 2] = '\0';
}

static bool prv_unhex(uint8_t *out, const char *hex) {
  if (!hex || strlen(hex) != CHAT_KEY_HEX_LEN) {
    return false;
  }
  for (int i = 0; i < CHAT_KEY_HEX_LEN; i++) {
    const char c = hex[i];
    const int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
    if (v < 0) {
      return false;
    }
    out[i / 2] = (i % 2) ? (out[i / 2] | v) : (v << 4);
  }
  return true;
}

static bool prv_str_eq(ChatDbStr str, const char *cstr) {
  return cstr && str.len == strlen(cstr) && memcmp(str.str, cstr, str.len) == 0;
}

// Pebblegram's chat list time: time today, weekday this week, else month/day.
static void prv_chat_time(char *out, size_t size, uint32_t utc) {
  if (!utc) {
    out[0] = '\0';
    return;
  }
  const time_t now = pbl_realtime();
  struct pbl_tm today = *pbl_override_localtime(&now);
  const time_t t = utc;
  struct pbl_tm when = *pbl_override_localtime(&t);
  const int days_ago = (today.tm_yday - when.tm_yday + 366) % 366;
  static const char *const weekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  if (when.tm_year == today.tm_year && days_ago == 0) {
    if (clock_is_24h_style()) {
    snprintf(out, size, "%u:%02u", (uint8_t)when.tm_hour, (uint8_t)when.tm_min);
  } else {
    snprintf(out, size, "%u:%02u %s", (uint8_t)((when.tm_hour + 11) % 12 + 1), (uint8_t)when.tm_min,
             when.tm_hour < 12 ? "AM" : "PM");
  }
  } else if (days_ago < 7 && now - t < 7 * 86400) {
    snprintf(out, size, "%s", weekdays[when.tm_wday]);
  } else {
    snprintf(out, size, "%u/%u", (uint8_t)(when.tm_mon + 1), (uint8_t)when.tm_mday);
  }
}

static void prv_message_time(char *out, size_t size, uint32_t utc) {
  const time_t t = utc;
  struct pbl_tm when = *pbl_override_localtime(&t);
  if (clock_is_24h_style()) {
    snprintf(out, size, "%u:%02u", (uint8_t)when.tm_hour, (uint8_t)when.tm_min);
  } else {
    snprintf(out, size, "%u:%02u %s", (uint8_t)((when.tm_hour + 11) % 12 + 1), (uint8_t)when.tm_min,
             when.tm_hour < 12 ? "AM" : "PM");
  }
}

////////////////////////////
// Reading the chat db
////////////////////////////

typedef struct {
  char kind;
  const uint8_t *chat_key; // messages of this chat only
  RowRef *rows;
  int count;
  int cap;
} Collect;

static uint32_t prv_row_time(const uint8_t *key, const uint8_t *val, int val_len) {
  if (key[0] == CHAT_DB_KIND_CHAT) {
    ChatDbChat chat;
    return chat_db_parse_chat(val, val_len, &chat) ? chat.last_activity : 0;
  }
  ChatDbMessage message;
  return chat_db_parse_message(val, val_len, &message) ? message.time : 0;
}

// Keeps the cap newest rows of a kind.
static bool prv_collect(const uint8_t *key, int key_len, const uint8_t *val, int val_len,
                        void *context) {
  Collect *c = context;
  if (key[0] != c->kind || key_len > (int)sizeof(c->rows[0].key)) {
    return true;
  }
  if (c->chat_key && memcmp(key + 1, c->chat_key, CHAT_DB_CHAT_KEY_LEN) != 0) {
    return true;
  }
  RowRef row = {.key_len = key_len, .time = prv_row_time(key, val, val_len)};
  memcpy(row.key, key, key_len);
  if (c->count < c->cap) {
    c->rows[c->count++] = row;
    return true;
  }
  int oldest = 0;
  for (int i = 1; i < c->count; i++) {
    if (c->rows[i].time < c->rows[oldest].time) {
      oldest = i;
    }
  }
  if (row.time > c->rows[oldest].time) {
    c->rows[oldest] = row;
  }
  return true;
}

static int prv_compare_time(const void *a, const void *b) {
  const uint32_t ta = ((const RowRef *)a)->time;
  const uint32_t tb = ((const RowRef *)b)->time;
  return (ta > tb) - (ta < tb);
}

// Rows of a kind, oldest first.
static int prv_rows(char kind, const uint8_t *chat_key, RowRef *rows, int cap) {
  if (!rows) {
    return 0;
  }
  Collect c = {.kind = kind, .chat_key = chat_key, .rows = rows, .cap = cap};
  chat_db_each(prv_collect, &c);
  qsort(rows, c.count, sizeof(RowRef), prv_compare_time);
  return c.count;
}

// Row lists live on the heap, not the stack: each row is handed to the UI, which lays out and
// draws on top of the caller's frame, and a system app's 4 KB stack can't also hold 32 of them
// (getafix overflowed it scrolling back through a chat). Free with app_free(); null when out of
// memory, which prv_rows() treats as no rows.
static RowRef *prv_rows_alloc(int cap) {
  return app_malloc(cap * sizeof(RowRef));
}

// The record's value, app heap allocated; NULL if gone.
static uint8_t *prv_read(const RowRef *row, int *len_out) {
  const int len = chat_db_get_len(row->key, row->key_len);
  if (len <= 0) {
    return nullptr;
  }
  uint8_t *val = app_malloc(len);
  if (val && chat_db_read(row->key, row->key_len, val, len) != 0) {
    app_free(val);
    val = nullptr;
  }
  *len_out = len;
  return val;
}

////////////////////////////
// Delivering to the UI
////////////////////////////

static DictionaryIterator *prv_begin(const char *type) {
  static DictionaryIterator iter;
  dict_write_begin(&iter, s_ds.in, sizeof(s_ds.in));
  dict_write_cstring(&iter, MESSAGE_KEY_Type, type);
  return &iter;
}

static void prv_deliver(DictionaryIterator *iter) {
  const uint32_t len = dict_write_end(iter);
  if (!s_ds.inbox_received || len == 0) {
    return;
  }
  DictionaryIterator read;
  dict_read_begin_from_buffer(&read, s_ds.in, len);
  s_ds.inbox_received(&read, nullptr);
}

static void prv_deliver_simple(const char *type, uint32_t key, const char *value) {
  DictionaryIterator *iter = prv_begin(type);
  if (value) {
    dict_write_cstring(iter, key, value);
  }
  prv_deliver(iter);
}

static void prv_deliver_done(const char *type, int count, int transfer_id) {
  DictionaryIterator *iter = prv_begin(type);
  dict_write_int32(iter, MESSAGE_KEY_Count, count);
  if (transfer_id) {
    dict_write_int32(iter, MESSAGE_KEY_ImageTransferId, transfer_id);
  }
  prv_deliver(iter);
}

static void prv_deliver_message(const char *type, int index, int count, int transfer_id,
                                const ChatDbMessage *m) {
  char meta[MAX_META_BYTES + 1];
  prv_message_time(meta, sizeof(meta), m->time);
  if (m->status.len) {
    // "time|status": the app shows the status under my newest message
    const size_t at = strlen(meta);
    snprintf(meta + at, sizeof(meta) - at, "|%.*s", (int)m->status.len, m->status.str);
  }
  DictionaryIterator *iter = prv_begin(type);
  dict_write_int32(iter, MESSAGE_KEY_Index, index);
  dict_write_int32(iter, MESSAGE_KEY_Count, count);
  if (transfer_id) {
    dict_write_int32(iter, MESSAGE_KEY_ImageTransferId, transfer_id);
  }
  prv_write_str(iter, MESSAGE_KEY_MessageId, m->id, MAX_ID_BYTES);
  prv_write_str(iter, MESSAGE_KEY_Sender, m->sender, MAX_SENDER_BYTES);
  prv_write_str(iter, MESSAGE_KEY_Text, m->text, MAX_TEXT_BYTES);
  if (m->reactions.len) {
    prv_write_str(iter, MESSAGE_KEY_Reactions, m->reactions, MAX_REACTIONS_BYTES);
  }
  dict_write_cstring(iter, MESSAGE_KEY_MessageMeta, meta);
  if (m->reply_text.len || m->reply_sender.len) {
    prv_write_str(iter, MESSAGE_KEY_ReplySender, m->reply_sender, MAX_SENDER_BYTES);
    prv_write_str(iter, MESSAGE_KEY_ReplyText, m->reply_text, MAX_REPLY_BYTES);
  }
  dict_write_int32(iter, MESSAGE_KEY_IsOutgoing, (m->flags & ChatDbMessageFlagOutgoing) ? 1 : 0);
  if (m->image_token.len) {  // the UI asks the phone for it with get_image when it scrolls into view
    prv_write_str(iter, MESSAGE_KEY_ImageToken, m->image_token, MAX_ID_BYTES);
    dict_write_int32(iter, MESSAGE_KEY_ImageWidth, m->image_width);
    dict_write_int32(iter, MESSAGE_KEY_ImageHeight, m->image_height);
  }
  prv_deliver(iter);
}

////////////////////////////
// Chat list
////////////////////////////

static bool prv_forward(const uint8_t *dict, size_t len);

// A network's comma separated features, "" when the phone hasn't said.
// Returns true when the phone has written a features record for this network (i.e. it is enabled).
static bool prv_read_features(uint8_t network, char *out, size_t size) {
  out[0] = '\0';
  const uint8_t key[] = {CHAT_DB_KIND_FEATURES, network};
  uint8_t val[130];
  const int len = chat_db_get_len(key, sizeof(key));
  ChatDbStr features;
  if (len > 0 && len <= (int)sizeof(val) && chat_db_read(key, sizeof(key), val, len) == 0 &&
      chat_db_parse_features(val, len, &features)) {
    prv_copy_str(out, features.str, features.len, size - 1);
    return true;
  }
  return false;
}

// The db is the phone's cache: missing meta or another schema means it was written by other
// firmware (or not at all), so ask the phone to wipe it and send everything again.
static void prv_check_meta(void) {
  if (s_ds.reset_asked) {
    return;
  }
  const uint8_t key = CHAT_DB_KIND_META;
  uint8_t val[8];
  const int len = chat_db_get_len(&key, 1);
  ChatDbMeta meta;
  if (len > 0 && len <= (int)sizeof(val) && chat_db_read(&key, 1, val, len) == 0 &&
      chat_db_parse_meta(val, len, &meta) && meta.schema == CHAT_DB_VERSION) {
    return;
  }
  uint8_t buf[32];
  DictionaryIterator iter;
  dict_write_begin(&iter, buf, sizeof(buf));
  dict_write_cstring(&iter, MESSAGE_KEY_Command, "reset_db");
  s_ds.reset_asked = prv_forward(buf, dict_write_end(&iter));
}

// Each network's own features: the UI builds a chat's menus from its network's
static void prv_deliver_features(void) {
  char features[128];
  for (uint8_t n = 0; n < ChatDbNetworkCount; n++) {
    const bool enabled = prv_read_features(n, features, sizeof(features));
    DictionaryIterator *iter = prv_begin("features");
    dict_write_int32(iter, MESSAGE_KEY_Network, n);
    dict_write_cstring(iter, MESSAGE_KEY_Text, features);
    dict_write_int32(iter, MESSAGE_KEY_Count, enabled ? 1 : 0);
    prv_deliver(iter);
  }
}

static void prv_deliver_settings(void) {
  char features[128];
  prv_read_features(ChatDbNetworkBeeper, features, sizeof(features));

  // The canned replies the phone app set for notification replies
  char canned[200] = "";
  iOSNotifPrefs *prefs = ios_notif_pref_db_get_prefs((const uint8_t *)SEND_TEXT_NOTIF_PREF_KEY,
                                                     strlen(SEND_TEXT_NOTIF_PREF_KEY));
  for (int i = 0; prefs && i < prefs->action_group.num_actions; i++) {
    struct pbl_string_list *list = attribute_get_string_list(
        &prefs->action_group.actions[i].attr_list, AttributeIdCannedResponses);
    const size_t n = list ? pbl_string_list_count(list) : 0;
    for (size_t j = 0; j < n; j++) {
      const size_t used = strlen(canned);
      snprintf(canned + used, sizeof(canned) - used, "%s%s", used ? "|" : "",
               pbl_string_list_get_at(list, j));
    }
    if (n) {
      break;
    }
  }
  if (prefs) {
    ios_notif_pref_db_free_prefs(prefs);
  }

  DictionaryIterator *iter = prv_begin("settings");
  if (canned[0]) {
    dict_write_cstring(iter, MESSAGE_KEY_CannedReplies, canned);
  }
  dict_write_cstring(iter, MESSAGE_KEY_Text, features);
  prv_deliver(iter);
  prv_deliver_features();
}

// Answers get_favorites: every favourite, then favorites_done.
static void prv_deliver_favorites(void) {
  RowRef *rows = prv_rows_alloc(MAX_CHATS);
  if (!rows) {
    return;  // low heap: keep what the UI shows, an empty list would wipe it
  }
  const int count = prv_rows(CHAT_DB_KIND_FAVORITE, nullptr, rows, MAX_CHATS);
  // In the phone's order (storage order changes as rows are rewritten)
  for (int i = 0; i < count; i++) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbFavorite fav;
    rows[i].time = (val && chat_db_parse_favorite(val, len, &fav)) ? fav.order : UINT8_MAX;
    app_free(val);
    for (int j = i; j > 0 && rows[j - 1].time > rows[j].time; j--) {
      RowRef swap = rows[j];
      rows[j] = rows[j - 1];
      rows[j - 1] = swap;
    }
  }
  int delivered = 0;
  for (int i = 0; i < count; i++) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbFavorite fav;
    if (val && chat_db_parse_favorite(val, len, &fav)) {
      char id[CHAT_KEY_HEX_LEN + 1];
      prv_hex(id, rows[i].key + 1, CHAT_DB_CHAT_KEY_LEN);
      DictionaryIterator *iter = prv_begin("favorite");
      dict_write_int32(iter, MESSAGE_KEY_Index, delivered++);
      dict_write_cstring(iter, MESSAGE_KEY_ChatId, id);
      dict_write_int32(iter, MESSAGE_KEY_Network, fav.network);
      prv_write_str(iter, MESSAGE_KEY_Sender, fav.name, MAX_TITLE_BYTES);
      prv_write_str(iter, MESSAGE_KEY_Address, fav.address, MAX_TITLE_BYTES);
      prv_deliver(iter);
    }
    app_free(val);
  }
  app_free(rows);
  if (count > 0 && delivered == 0) {
    return;  // low heap: none could be read
  }
  prv_deliver_done("favorites_done", delivered, 0);
}

static void prv_hint_expired(void *data) {
  s_ds.hint_timer = nullptr;
  s_ds.has_hint = false;
}

static void prv_clear_hint(void) {
  if (s_ds.hint_timer) {
    app_timer_cancel(s_ds.hint_timer);
  }
  prv_hint_expired(nullptr);
}

#define HINT_MESSAGES 5  // a chat's newest messages a notification's is looked for in
// How far apart the notification's time and its message's may be: the notified message is the
// new one, not an older one that happens to read the same
#define HINT_SLACK_S 60
#define HINT_CHATS 64

// Whether the chat holds the notification's message: incoming, posted then, its text
static bool prv_chat_holds_hinted_message(const uint8_t *chat_key, RowRef *rows) {
  const int count = prv_rows(CHAT_DB_KIND_MESSAGE, chat_key, rows, MAX_ROWS);
  const uint32_t t = s_ds.hint.time;
  bool found = false;
  for (int i = count - 1; i >= 0 && i >= count - HINT_MESSAGES && !found; i--) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbMessage m;
    found = val && chat_db_parse_message(val, len, &m) &&
            !(m.flags & ChatDbMessageFlagOutgoing) &&
            m.time + HINT_SLACK_S >= t && m.time <= t + HINT_SLACK_S &&
            chat_db_text_in_notification(m.text, s_ds.hint.body);
    app_free(val);
  }
  return found;
}

// The notification's chat, when the watch has it and it is surely that one: the chat the phone
// named, or, when it can't (iOS), the only chat holding the notified message. Never a guess (a
// title can't tell two chats of the same name apart): a reply to the wrong chat goes to the
// wrong people. out gets its id, or "".
static bool prv_find_hinted_chat(char *out) {
  out[0] = '\0';
  uint8_t key[1 + CHAT_DB_CHAT_KEY_LEN] = {CHAT_DB_KIND_CHAT};
  if (s_ds.hint.chat_id[0]) {
    if (!prv_unhex(key + 1, s_ds.hint.chat_id) || chat_db_get_len(key, sizeof(key)) <= 0) {
      return false;  // not on the watch yet
    }
    prv_hex(out, key + 1, CHAT_DB_CHAT_KEY_LEN);
    return true;
  }
  if (!s_ds.hint.body[0]) {
    return false;
  }
  RowRef *chats = prv_rows_alloc(HINT_CHATS);
  RowRef *rows = prv_rows_alloc(MAX_ROWS);
  const int chat_count = rows ? prv_rows(CHAT_DB_KIND_CHAT, nullptr, chats, HINT_CHATS) : 0;
  int matches = 0;
  for (int i = 0; i < chat_count && matches < 2; i++) {
    int len;
    uint8_t *val = prv_read(&chats[i], &len);
    ChatDbChat chat;
    // Only chats active about then: each look through messages reads the whole db
    const bool recent = val && chat_db_parse_chat(val, len, &chat) && s_ds.hint.time &&
                        chat.last_activity + HINT_SLACK_S >= s_ds.hint.time;
    app_free(val);
    if (recent && prv_chat_holds_hinted_message(chats[i].key + 1, rows) && matches++ == 0) {
      prv_hex(out, chats[i].key + 1, CHAT_DB_CHAT_KEY_LEN);
    }
  }
  app_free(rows);
  app_free(chats);
  if (matches != 1) {
    out[0] = '\0';
  }
  return matches == 1;
}

// Answers get_chats.
static void prv_deliver_chats(void);

// Opens the notification's chat when the watch has it; true if it did. Otherwise, with or_list,
// leaves any open chat for the list (a reply there would go to the wrong chat) and waits a while
// for the phone to send the chat.
static bool prv_open_hinted_chat(bool or_list) {
  char id[CHAT_KEY_HEX_LEN + 1];
  const bool found = prv_find_hinted_chat(id);
  bool opened = false;
  if (found || or_list) {
    prv_deliver_chats();
    // "": the list; a chat past the list's newest isn't. A retry tries only once it's listed:
    // opening closes menus and leaves a search, for nothing if it can't open
    if (or_list || chat_ui_lists_chat(id)) {
      opened = chat_ui_open_chat(id) && found;
    }
    if (opened && s_ds.hint.draft[0]) {
      chat_ui_set_draft(s_ds.hint.draft);
    }
  }
  if (opened) {
    prv_clear_hint();
  } else if ((found || or_list) && !s_ds.hint_timer) {
    // Not on the watch yet, or past the list's newest: the phone may still be swapping an older
    // chat out for it (its deletes and inserts arrive apart), so the next db change tries again
    s_ds.hint_timer = app_timer_register(HINT_WAIT_MS, prv_hint_expired, nullptr);
  }
  return opened;
}

static void prv_deliver_chats(void) {
  RowRef *rows = prv_rows_alloc(MAX_CHATS);
  if (!rows) {
    s_ds.chats_stale = true;  // low heap: keep what the UI shows and try again later
    return;
  }
  const int count = prv_rows(CHAT_DB_KIND_CHAT, nullptr, rows, MAX_CHATS);
  uint32_t oldest_sync = UINT32_MAX;
  int delivered = 0;
  for (int i = count - 1; i >= 0; i--) { // newest first
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbChat chat;
    if (!val || !chat_db_parse_chat(val, len, &chat)) {
      app_free(val);
      continue;
    }
    char id[CHAT_KEY_HEX_LEN + 1];
    prv_hex(id, rows[i].key + 1, CHAT_DB_CHAT_KEY_LEN);
    char meta[MAX_META_BYTES + 1];
    char when[12];
    prv_chat_time(when, sizeof(when), chat.last_activity);
    snprintf(meta, sizeof(meta), "%s|%s%s%s", when, (chat.flags & ChatDbChatFlagGroup) ? "g" : "",
             (chat.flags & ChatDbChatFlagMuted) ? "m" : "",
             (chat.flags & ChatDbChatFlagContact) ? "c" : "");
    if (chat.synced < oldest_sync) {
      oldest_sync = chat.synced;
    }

    DictionaryIterator *iter = prv_begin("chat");
    dict_write_int32(iter, MESSAGE_KEY_Index, delivered);
    dict_write_int32(iter, MESSAGE_KEY_Count, count);
    dict_write_cstring(iter, MESSAGE_KEY_ChatId, id);
    prv_write_str(iter, MESSAGE_KEY_Sender, chat.title, MAX_TITLE_BYTES);
    prv_write_str(iter, MESSAGE_KEY_Text, chat.preview, MAX_PREVIEW_BYTES);
    dict_write_int32(iter, MESSAGE_KEY_IsUnread, chat.unread_count > 0);
    dict_write_int32(iter, MESSAGE_KEY_UnreadCount, chat.unread_count);
    dict_write_cstring(iter, MESSAGE_KEY_MessageMeta, meta);
    dict_write_int32(iter, MESSAGE_KEY_Network, chat.network);
    if (chat.address.len) {
      prv_write_str(iter, MESSAGE_KEY_Address, chat.address, MAX_TITLE_BYTES);
    }
    app_free(val);
    prv_deliver(iter);
    delivered++;
  }
  app_free(rows);
  if (count > 0 && delivered == 0) {
    s_ds.chats_stale = true;  // low heap: none could be read
    return;
  }
  s_ds.chats_stale = false;
  prv_deliver_favorites();  // with the list, from storage: their bubbles show on the first paint
  prv_deliver_done("chats_done", delivered, 0);

  // Say how old the list is when the phone hasn't refreshed it lately
  const uint32_t now = pbl_realtime();
  const bool connected = pbl_pp_session_get_system() != nullptr;
  if (delivered && (!connected || now - oldest_sync > STALE_SECS)) {
    char status[32];
    const uint32_t mins = (now - oldest_sync) / 60;
    if (mins < 60) {
      snprintf(status, sizeof(status), "Updated %lum ago", (unsigned long)mins);
    } else if (mins < 48 * 60) {
      snprintf(status, sizeof(status), "Updated %luh ago", (unsigned long)(mins / 60));
    } else {
      snprintf(status, sizeof(status), "Updated %lud ago", (unsigned long)(mins / 1440));
    }
    prv_deliver_simple("status", MESSAGE_KEY_Status, status);
  }
}

////////////////////////////
// Messages
////////////////////////////

static void prv_note_shown(const ChatDbMessage *m) {
  if (m->time > s_ds.newest_shown) {
    s_ds.newest_shown = m->time;
  }
}

static int prv_start_stream(StreamMode mode, bool silent, int count) {
  const int transfer_id = ++s_ds.transfer_seq;
  DictionaryIterator *iter = prv_begin("messages_start");
  dict_write_int32(iter, MESSAGE_KEY_Count, count);
  dict_write_int32(iter, MESSAGE_KEY_Index, mode);
  if (silent) {
    dict_write_cstring(iter, MESSAGE_KEY_Text, "silent");
  }
  dict_write_int32(iter, MESSAGE_KEY_ImageTransferId, transfer_id);
  prv_deliver(iter);
  return transfer_id;
}

// The cached message rows [from, to) as the UI's window: the initial load (mode initial) or an
// older or newer page, which replaces the window once complete. As the watchapp's phone side did.
static void prv_deliver_window_rows(StreamMode mode, bool silent, const RowRef *rows, int from,
                                    int to) {
  const int count = to - from;
  const int transfer_id = prv_start_stream(mode, silent, count);
  for (int i = from; i < to; i++) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbMessage m;
    if (val && chat_db_parse_message(val, len, &m)) {
      prv_deliver_message("message", i - from, count, transfer_id, &m);
      prv_note_shown(&m);
    }
    app_free(val);
  }
  prv_deliver_done("messages_done", count, transfer_id);
}

// New messages [from, to) of the open chat, appended. total is every message known, which the UI
// takes as the most rows it may keep, so its window isn't cut down.
static void prv_deliver_appended(const RowRef *rows, int from, int to, int total) {
  const int transfer_id = prv_start_stream(ModeNewer, false, total);
  for (int i = from; i < to; i++) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbMessage m;
    if (val && chat_db_parse_message(val, len, &m)) {
      prv_deliver_message("message_append", 0, total, transfer_id, &m);
      prv_note_shown(&m);
    }
    app_free(val);
  }
  prv_deliver_done("messages_done", total, transfer_id);
}

static uint32_t prv_hash(const uint8_t *b, int len) {
  uint32_t h = 2166136261u;  // FNV-1a
  for (int i = 0; i < len; i++) {
    h = (h ^ b[i]) * 16777619u;
  }
  return h;
}

// Remembers the open chat's newest rows; with deliver, sends each one that changed since as an
// update in place (Sent to Seen, a new reaction). Rows new to the tail were appended, not updated.
static void prv_check_tail(const RowRef *rows, int count, bool deliver) {
  ShownRow now[TAIL_ROWS];
  int n = 0;
  for (int i = count > TAIL_ROWS ? count - TAIL_ROWS : 0; i < count; i++) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    if (!val) {
      continue;
    }
    ShownRow *row = &now[n++];
    memcpy(row->key, rows[i].key, rows[i].key_len);
    row->key_len = rows[i].key_len;
    row->hash = prv_hash(val, len);
    for (int j = 0; deliver && j < s_ds.tail_count; j++) {
      const ShownRow *old = &s_ds.tail[j];
      if (old->key_len == row->key_len && memcmp(old->key, row->key, row->key_len) == 0) {
        ChatDbMessage m;
        if (old->hash != row->hash && chat_db_parse_message(val, len, &m)) {
          prv_deliver_message("message_update", 0, 0, 0, &m);
        }
        break;
      }
    }
    app_free(val);
  }
  memcpy(s_ds.tail, now, n * sizeof(now[0]));
  s_ds.tail_count = n;
}

// Nothing older or newer to show.
static void prv_deliver_no_more(bool silent) {
  DictionaryIterator *iter = prv_begin("messages_done");
  dict_write_int32(iter, MESSAGE_KEY_Count, 0);
  if (silent) {
    dict_write_cstring(iter, MESSAGE_KEY_Text, "silent");
  }
  prv_deliver(iter);
}

// Index of the cached message with this id, -1 if none.
static int prv_find_message(const RowRef *rows, int count, const char *id) {
  for (int i = 0; id && i < count; i++) {
    int len;
    uint8_t *val = prv_read(&rows[i], &len);
    ChatDbMessage m;
    const bool match = val && chat_db_parse_message(val, len, &m) && prv_str_eq(m.id, id);
    app_free(val);
    if (match) {
      return i;
    }
  }
  return -1;
}

// First row of a window around the anchor with older_ahead rows before it, as the watchapp's
// phone side chose it (messageWindowAroundAnchor).
static int prv_window_start(int count, int anchor, int older_ahead) {
  int start = anchor < 0 ? count - WINDOW_ROWS : anchor - older_ahead;
  if (start + WINDOW_ROWS > count) {
    start = count - WINDOW_ROWS;
  }
  return start < 0 ? 0 : start;
}

static void prv_deliver_window(const uint8_t *chat_key) {
  RowRef *rows = prv_rows_alloc(MAX_ROWS);
  const int count = prv_rows(CHAT_DB_KIND_MESSAGE, chat_key, rows, MAX_ROWS);
  s_ds.newest_shown = 0;
  prv_deliver_window_rows(ModeInitial, false, rows, prv_window_start(count, -1, 0), count);
  prv_check_tail(rows, count, false);
  app_free(rows);
}

// An older or newer page from the cache, around the selected message (anchor_id), past the
// window's edge message (edge_id). False if the cache has nothing past the edge.
static bool prv_deliver_page(const uint8_t *chat_key, StreamMode mode, bool silent,
                             const char *edge_id, const char *anchor_id) {
  RowRef *rows = prv_rows_alloc(MAX_ROWS);
  const int count = prv_rows(CHAT_DB_KIND_MESSAGE, chat_key, rows, MAX_ROWS);
  const int edge = prv_find_message(rows, count, edge_id);
  const bool more = (mode == ModeOlder) ? edge > 0 : (edge >= 0 && edge < count - 1);
  if (more) {
    const int start = prv_window_start(count, prv_find_message(rows, count, anchor_id), 4);
    const int end = start + WINDOW_ROWS < count ? start + WINDOW_ROWS : count;
    prv_deliver_window_rows(mode, silent, rows, start, end);
  }
  app_free(rows);
  return more;
}

static void prv_deliver_context(const uint8_t *chat_key, const char *id, bool full_text) {
  RowRef *rows = prv_rows_alloc(MAX_ROWS);
  const int count = prv_rows(CHAT_DB_KIND_MESSAGE, chat_key, rows, MAX_ROWS);
  const int i = prv_find_message(rows, count, id);
  int len = 0;
  uint8_t *val = i >= 0 ? prv_read(&rows[i], &len) : nullptr;
  app_free(rows);
  ChatDbMessage m;
  const bool found = val && chat_db_parse_message(val, len, &m);

  DictionaryIterator *iter = prv_begin("message_context");
  dict_write_cstring(iter, MESSAGE_KEY_MessageId, id ? id : "");
  if (!found) {
    dict_write_cstring(iter, MESSAGE_KEY_Sender, full_text ? "" : "Reply");
    dict_write_cstring(iter, MESSAGE_KEY_Text, "Message not loaded");
  } else if (full_text) {
    dict_write_cstring(iter, MESSAGE_KEY_Sender, "");
    prv_write_str(iter, MESSAGE_KEY_Text, m.text, MAX_TEXT_BYTES);
  } else {
    ChatDbStr sender = m.reply_sender.len ? m.reply_sender : (ChatDbStr){"Reply", 5};
    prv_write_str(iter, MESSAGE_KEY_Sender, sender, MAX_SENDER_BYTES);
    prv_write_str(iter, MESSAGE_KEY_Text, m.reply_text, MAX_TEXT_BYTES);
  }
  app_free(val);
  prv_deliver(iter);
}

////////////////////////////
// Commands from the UI
////////////////////////////

static const char *prv_tuple_str(DictionaryIterator *iter, uint32_t key) {
  Tuple *t = dict_find(iter, key);
  return (t && t->type == TUPLE_CSTRING) ? t->value->cstring : nullptr;
}

static bool prv_forward(const uint8_t *dict, size_t len) {
  return chat_service_send(dict, len);
}

static bool prv_avatar_asked(const uint8_t *key) {
  for (int i = 0; i < s_ds.avatar_asked_count; i++) {
    if (memcmp(s_ds.avatar_asked[i], key, CHAT_DB_CHAT_KEY_LEN) == 0) {
      return true;
    }
  }
  return false;
}

// Asks for the next queued picture, then schedules the one after. A send that fails (phone gone
// or the link backed up) drops the rest of the queue rather than blocking on each in turn.
static void prv_send_next_avatar(void *data) {
  s_ds.avatar_timer = nullptr;
  const int size = chat_ui_avatar_size();
  while (s_ds.avatar_queue_next < s_ds.avatar_queue_len) {
    const uint8_t *key = s_ds.avatar_queue[s_ds.avatar_queue_next++];
    char id[CHAT_KEY_HEX_LEN + 1];
    prv_hex(id, key, CHAT_DB_CHAT_KEY_LEN);
    if (size <= 0 || prv_avatar_asked(key) || chat_ui_has_avatar(id) ||
        chat_ui_load_cached_avatar(id) || !pbl_pp_session_get_system()) {
      continue;
    }
    char size_text[8];
    snprintf(size_text, sizeof(size_text), "%u", (uint8_t)size);
    uint8_t buf[96];
    DictionaryIterator iter;
    dict_write_begin(&iter, buf, sizeof(buf));
    dict_write_cstring(&iter, MESSAGE_KEY_Command, "get_avatar");
    dict_write_cstring(&iter, MESSAGE_KEY_ChatId, id);
    dict_write_cstring(&iter, MESSAGE_KEY_Text, size_text);
    if (!prv_forward(buf, dict_write_end(&iter))) {
      s_ds.avatar_queue_len = 0;
      return;
    }
    if (s_ds.avatar_asked_count < AVATAR_REQUESTS) {
      memcpy(s_ds.avatar_asked[s_ds.avatar_asked_count++], key, CHAT_DB_CHAT_KEY_LEN);
    }
    s_ds.avatar_timer = app_timer_register(AVATAR_GAP_MS, prv_send_next_avatar, nullptr);
    return;
  }
  s_ds.avatar_queue_len = 0;
}

// The phone sends the newest chats' pictures on request, as the watchapp's phone side did
// (avatar_start / avatar / avatar_done); the watch keeps each one for AVATAR_MAX_AGE_S.
static void prv_request_avatars(void) {
  if (chat_ui_avatar_size() <= 0) {
    return;
  }
  RowRef *rows = prv_rows_alloc(MAX_CHATS);
  if (!rows) {
    return;  // low heap: keep the queue
  }
  const int count = prv_rows(CHAT_DB_KIND_CHAT, nullptr, rows, MAX_CHATS);
  s_ds.avatar_queue_len = 0;
  s_ds.avatar_queue_next = 0;
  for (int i = count - 1; i >= 0 && s_ds.avatar_queue_len < AVATAR_REQUESTS; i--) {  // newest first
    if (!prv_avatar_asked(rows[i].key + 1)) {
      memcpy(s_ds.avatar_queue[s_ds.avatar_queue_len++], rows[i].key + 1, CHAT_DB_CHAT_KEY_LEN);
    }
  }
  app_free(rows);
  if (s_ds.avatar_queue_len && !s_ds.avatar_timer) {
    s_ds.avatar_timer = app_timer_register(AVATAR_FIRST_DELAY_MS, prv_send_next_avatar, nullptr);
  }
}

int chat_ds_cached_avatar(const char *chat_id, uint8_t *buf, int len) {
  uint8_t key[CHAT_DB_CHAT_KEY_LEN];
  if (!prv_unhex(key, chat_id)) {
    return -1;
  }
  // Offline, an old picture beats none.
  const time_t now = pbl_realtime();
  const uint32_t not_before = pbl_pp_session_get_system() && now > AVATAR_MAX_AGE_S
                                  ? now - AVATAR_MAX_AGE_S : 0;
  return chat_db_avatar_read(key, chat_ui_avatar_size(), not_before, buf, len);
}

void chat_ds_save_avatar(const char *chat_id, const uint8_t *data, int len) {
  uint8_t key[CHAT_DB_CHAT_KEY_LEN];
  if (prv_unhex(key, chat_id)) {
    chat_db_avatar_write(key, chat_ui_avatar_size(), pbl_realtime(), data, len);
  }
}

static void prv_handle_command(const uint8_t *dict, size_t len) {
  DictionaryIterator iter;
  dict_read_begin_from_buffer(&iter, dict, len);
  const char *cmd = prv_tuple_str(&iter, MESSAGE_KEY_Command);
  if (!cmd) {
    return;
  }
  const char *text = prv_tuple_str(&iter, MESSAGE_KEY_Text);
  const char *reply_to = prv_tuple_str(&iter, MESSAGE_KEY_ReplyTo);
  const char *message_id = prv_tuple_str(&iter, MESSAGE_KEY_MessageId);
  uint8_t chat_key[CHAT_DB_CHAT_KEY_LEN];
  const bool has_chat = prv_unhex(chat_key, prv_tuple_str(&iter, MESSAGE_KEY_ChatId));
  const bool silent = text && strcmp(text, "silent") == 0;

  if (strcmp(cmd, "get_chats") == 0) {
    s_ds.chat_open = false;
    prv_check_meta();
    prv_deliver_settings();
    if (s_ds.has_hint) {
      prv_open_hinted_chat(true);
    } else {
      prv_deliver_chats();
    }
    prv_request_avatars();
  } else if (strcmp(cmd, "get_messages") == 0 && has_chat) {
    prv_clear_hint();  // a chat is open: don't jump to another one
    s_ds.chat_open = true;
    memcpy(s_ds.open_chat, chat_key, sizeof(chat_key));
    prv_deliver_window(chat_key);
    prv_forward(dict, len); // the phone marks the chat read and refreshes it
  } else if (strcmp(cmd, "get_older_messages") == 0 && has_chat) {
    // The edge is the oldest message shown (ReplyTo); past the cache, the phone pages
    if (!prv_deliver_page(chat_key, ModeOlder, silent, reply_to, message_id) &&
        !prv_forward(dict, len)) {
      prv_deliver_no_more(silent);
    }
  } else if (strcmp(cmd, "get_newer_messages") == 0 && has_chat) {
    if (!prv_deliver_page(chat_key, ModeNewer, silent, reply_to, message_id)) {
      prv_deliver_no_more(silent);
    }
  } else if (strcmp(cmd, "get_message_text") == 0 && has_chat) {
    prv_deliver_context(chat_key, message_id, true);
  } else if (strcmp(cmd, "get_context") == 0 && has_chat) {
    prv_deliver_context(chat_key, message_id, false);
  } else if (strcmp(cmd, "get_favorites") == 0) {
    prv_deliver_favorites();
  } else if (strcmp(cmd, "leave_chat") == 0) {
    s_ds.chat_open = false;
    // A pending change timer delivers it once the phone's writes settle
    if (s_ds.chats_stale && !s_ds.change_timer) {
      prv_deliver_chats();
      prv_request_avatars();
    }
  } else if (strcmp(cmd, "get_image") == 0 || strcmp(cmd, "cancel_image") == 0) {
    // The phone fetches and shrinks the photo; a lost request is retried by the UI
    prv_forward(dict, len);
  } else if (strcmp(cmd, "archive_chat") == 0 || strcmp(cmd, "mark_unread") == 0 ||
             strcmp(cmd, "mark_read") == 0 || strcmp(cmd, "app_open") == 0 ||
             strcmp(cmd, "search_chats") == 0 || strcmp(cmd, "view_archive") == 0) {
    // The phone does it, then syncs the chats. app_open is a heartbeat: nothing to say if it's lost
    const bool sent = prv_forward(dict, len);
    if (sent && s_ds.chat_open &&
        (strcmp(cmd, "archive_chat") == 0 || strcmp(cmd, "mark_unread") == 0)) {
      // The UI shows it done: older chat_db changes would undo it; the phone's sync brings it
      s_ds.chats_stale = false;
      if (s_ds.change_timer && !s_ds.has_hint) {  // a hint still needs the timer to open its chat
        app_timer_cancel(s_ds.change_timer);
        s_ds.change_timer = nullptr;
        prv_deliver_features();  // the one part of the change that isn't the list
      }
    }
    if (!sent && strcmp(cmd, "app_open") != 0) {
      // A passing note: "error" in the list means the account failed to sign in
      prv_deliver_simple("status", MESSAGE_KEY_Status, "Phone not connected");
    }
  } else if (strcmp(cmd, "kb_suggest") == 0 || strcmp(cmd, "kb_decode") == 0) {
    prv_forward(dict, len);  // the keyboard's own words stand if the phone isn't there
  } else if (strcmp(cmd, "send_message") == 0 || strcmp(cmd, "edit_message") == 0 ||
             strcmp(cmd, "delete_message") == 0 || strcmp(cmd, "send_reaction") == 0 ||
             strcmp(cmd, "send_gif") == 0 || strcmp(cmd, "gif_search") == 0) {
    if (!prv_forward(dict, len)) {
      const char *what = (cmd[0] == 'e')                         ? "Edit"
                         : (cmd[0] == 'd')                       ? "Delete"
                         : (cmd[0] == 'g')                       ? "GIF search"
                         : (strcmp(cmd, "send_reaction") == 0)   ? "Reaction"
                                                                 : "Send";
      char error[48];
      snprintf(error, sizeof(error), "%s failed: phone not connected", what);
      DictionaryIterator *iter = prv_begin("error");
      dict_write_cstring(iter, MESSAGE_KEY_Error, error);
      if (message_id) {
        dict_write_cstring(iter, MESSAGE_KEY_MessageId, message_id);  // a GIF search's id
      }
      prv_deliver(iter);
    }
  }
  // Not needed without the watchapp's phone side: chat_first_paint, prefetch_*, save_draft,
  // start_qr.
}

typedef struct {
  size_t len;
  uint8_t dict[];
} Command;

static void prv_process_outbox(void *data) {
  Command *command = data;
  s_ds.out_busy = false;
  if (s_ds.outbox_sent) {
    DictionaryIterator iter;
    dict_read_begin_from_buffer(&iter, command->dict, command->len);
    s_ds.outbox_sent(&iter, nullptr);
  }
  prv_handle_command(command->dict, command->len);
  app_free(command);
}

////////////////////////////
// AppMessage shim
////////////////////////////

AppMessageResult chat_am_open(uint32_t size_inbound, uint32_t size_outbound) {
  return APP_MSG_OK;
}

AppMessageResult chat_am_outbox_begin(DictionaryIterator **iterator) {
  if (s_ds.out_busy) {
    return APP_MSG_BUSY;
  }
  dict_write_begin(&s_ds.out_iter, s_ds.out, sizeof(s_ds.out));
  *iterator = &s_ds.out_iter;
  return APP_MSG_OK;
}

AppMessageResult chat_am_outbox_send(void) {
  const uint32_t len = dict_write_end(&s_ds.out_iter);
  Command *command = app_malloc(sizeof(Command) + len);
  if (!command) {
    return APP_MSG_OUT_OF_MEMORY;
  }
  command->len = len;
  memcpy(command->dict, s_ds.out, len);
  s_ds.out_busy = true;
  // Like AppMessage, answer after the caller returns
  app_timer_register(0, prv_process_outbox, command);
  return APP_MSG_OK;
}

AppMessageInboxReceived chat_am_register_inbox_received(AppMessageInboxReceived cb) {
  AppMessageInboxReceived old = s_ds.inbox_received;
  s_ds.inbox_received = cb;
  return old;
}

AppMessageInboxDropped chat_am_register_inbox_dropped(AppMessageInboxDropped cb) {
  return nullptr; // nothing is ever dropped
}

AppMessageOutboxSent chat_am_register_outbox_sent(AppMessageOutboxSent cb) {
  AppMessageOutboxSent old = s_ds.outbox_sent;
  s_ds.outbox_sent = cb;
  return old;
}

AppMessageOutboxFailed chat_am_register_outbox_failed(AppMessageOutboxFailed cb) {
  AppMessageOutboxFailed old = s_ds.outbox_failed;
  s_ds.outbox_failed = cb;
  return old;
}

////////////////////////////
// Phone and chat db changes
////////////////////////////

static void prv_from_phone(const uint8_t *dict, size_t len) {
  if (!s_ds.inbox_received || len > sizeof(s_ds.in)) {
    return;
  }
  memcpy(s_ds.in, dict, len);
  DictionaryIterator iter;
  dict_read_begin_from_buffer(&iter, s_ds.in, len);
  s_ds.inbox_received(&iter, nullptr);
}


static void prv_apply_changes(void *data) {
  s_ds.change_timer = nullptr;
  prv_deliver_features();  // a reset refills them after the app asked
  if (s_ds.has_hint && prv_open_hinted_chat(false)) {
    return;  // the notification's chat just arrived
  }
  if (!s_ds.chat_open) {
    prv_deliver_chats();
    prv_request_avatars();  // pictures of new chats, or all of them if the phone wasn't there at launch
    return;
  }
  RowRef *rows = prv_rows_alloc(MAX_ROWS);
  const int count = prv_rows(CHAT_DB_KIND_MESSAGE, s_ds.open_chat, rows, MAX_ROWS);
  int from = count;
  while (from > 0 && rows[from - 1].time > s_ds.newest_shown) {
    from--;
  }
  if (from < count) {
    prv_deliver_appended(rows, from, count, count);
  }
  prv_check_tail(rows, count, true);
  app_free(rows);
  s_ds.chats_stale = true;
}

static void prv_blob_db_event(void *data, void *context) {
  struct blob_db_change change;
  if (!blob_db_get_change(data, &change) ||
      (!change.lost && (change.event.db_id != BlobDBIdChat))) {
    return;
  }
  if (s_ds.change_timer) {
    app_timer_reschedule(s_ds.change_timer, CHANGE_DELAY_MS);
  } else {
    s_ds.change_timer = app_timer_register(CHANGE_DELAY_MS, prv_apply_changes, nullptr);
  }
}

// "Open chat" on a notification while the app is already open (in the list or in a chat)
static void prv_hint_arrived(void) {
  // One hint is stored, one callback queued per arrival: a later one finds it taken, and keeps the timer
  if (!chat_service_take_launch_hint(&s_ds.hint)) {
    return;
  }
  if (s_ds.hint_timer) {
    app_timer_cancel(s_ds.hint_timer);
    s_ds.hint_timer = nullptr;
  }
  s_ds.has_hint = true;
  prv_open_hinted_chat(true);
}

bool chat_ds_phone_connected(void) {
  return pbl_pp_session_get_system() != nullptr;
}

bool chat_ds_has_launch_hint(void) {
  return s_ds.has_hint;
}

void chat_ds_init(void) {
  memset(&s_ds, 0, sizeof(s_ds));
  s_ds.has_hint = chat_service_take_launch_hint(&s_ds.hint);
  chat_service_set_handler(prv_from_phone);
  chat_service_set_hint_handler(prv_hint_arrived);
  s_ds.blob_db_subscriber = (struct pbl_wire_subscriber){
    .chan = &blob_db_chan,
    .fn = prv_blob_db_event,
  };
  pbl_wire_subscribe(&s_ds.blob_db_subscriber);
}

void chat_ds_deinit(void) {
  chat_service_set_handler(nullptr);
  chat_service_set_hint_handler(nullptr);
  pbl_wire_unsubscribe(&s_ds.blob_db_subscriber);
  if (s_ds.change_timer) {
    app_timer_cancel(s_ds.change_timer);
  }
  s_ds.change_timer = nullptr;
  prv_clear_hint();
  if (s_ds.avatar_timer) {
    app_timer_cancel(s_ds.avatar_timer);
  }
  s_ds.avatar_timer = nullptr;
}
