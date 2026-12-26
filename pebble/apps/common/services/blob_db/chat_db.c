/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pebble/services/blob_db/chat_db.h>
#include <pbl/settings/settings.h>
#include <pbl/util/units.h>

#define SETTINGS_FILE_NAME "/chatdb"
#define SETTINGS_FILE_SIZE (PBL_KIB(96))
#define AVATAR_FILE_PREFIX "chatav"
#define AVATAR_PATH_LEN (sizeof("/" AVATAR_FILE_PREFIX) + CHAT_DB_CHAT_KEY_LEN * 2)
#define AVATAR_MAX_FILES 100  // one 4 KiB PFS page each

typedef struct PBL_PACKED {
  uint32_t saved;
  uint8_t size;
} AvatarHeader;

typedef struct {
  uint8_t key[CHAT_DB_CHAT_KEY_LEN];
  uint32_t saved;  // 0 for an unreadable file, UINT32_MAX for one held open elsewhere
} AvatarEntry;

static struct {
  struct pbl_settings_file settings_file;
  struct pbl_mutex mutex;
  AvatarEntry *avatars;  // the saved pictures, loaded by the first new one
  int avatar_count;
} s_chat_db;

//////////////////////
// Parsing
//////////////////////

typedef struct {
  const uint8_t *pos;
  const uint8_t *end;
  bool ok;
} Reader;

static uint32_t prv_read_uint(Reader *r, int size) {
  if (!r->ok || r->end - r->pos < size) {
    r->ok = false;
    return 0;
  }
  uint32_t v = 0;
  for (int i = 0; i < size; i++) {
    v |= (uint32_t)r->pos[i] << (8 * i);
  }
  r->pos += size;
  return v;
}

static ChatDbStr prv_read_str(Reader *r, int len_size) {
  const uint16_t len = prv_read_uint(r, len_size);
  if (!r->ok || r->end - r->pos < len) {
    r->ok = false;
    return (ChatDbStr){0};
  }
  ChatDbStr s = {(const char *)r->pos, len};
  r->pos += len;
  return s;
}

// A complete value: every field read and nothing left over.
static bool prv_done(const Reader *r) {
  return r->ok && r->pos == r->end;
}

bool chat_db_parse_chat(const uint8_t *val, int val_len, ChatDbChat *out) {
  Reader r = {val, val + val_len, val_len > 0};
  if (prv_read_uint(&r, 1) != CHAT_DB_VERSION) {
    return false;
  }
  out->flags = prv_read_uint(&r, 1);
  out->network = prv_read_uint(&r, 1);
  out->unread_count = prv_read_uint(&r, 2);
  out->last_activity = prv_read_uint(&r, 4);
  out->synced = prv_read_uint(&r, 4);
  out->title = prv_read_str(&r, 1);
  out->preview = prv_read_str(&r, 1);
  out->address = prv_read_str(&r, 1);
  return prv_done(&r);
}

bool chat_db_parse_features(const uint8_t *val, int val_len, ChatDbStr *out) {
  Reader r = {val, val + val_len, val_len > 0};
  if (prv_read_uint(&r, 1) != CHAT_DB_VERSION) {
    return false;
  }
  *out = prv_read_str(&r, 1);
  return prv_done(&r);
}

bool chat_db_parse_favorite(const uint8_t *val, int val_len, ChatDbFavorite *out) {
  Reader r = {val, val + val_len, val_len > 0};
  if (prv_read_uint(&r, 1) != CHAT_DB_VERSION) {
    return false;
  }
  out->network = prv_read_uint(&r, 1);
  out->name = prv_read_str(&r, 1);
  out->address = prv_read_str(&r, 1);
  out->order = (r.ok && r.pos < r.end) ? prv_read_uint(&r, 1) : 0;
  return prv_done(&r);
}

bool chat_db_parse_meta(const uint8_t *val, int val_len, ChatDbMeta *out) {
  Reader r = {val, val + val_len, val_len > 0};
  if (prv_read_uint(&r, 1) != CHAT_DB_VERSION) {
    return false;
  }
  out->schema = prv_read_uint(&r, 1);
  out->epoch = prv_read_uint(&r, 4);
  return prv_done(&r);
}

bool chat_db_parse_hold(const uint8_t *val, int val_len, ChatDbHold *out) {
  Reader r = {val, val + val_len, val_len > 0};
  if (prv_read_uint(&r, 1) != CHAT_DB_VERSION) {
    return false;
  }
  out->until = prv_read_uint(&r, 4);
  out->apps = prv_read_str(&r, 1);
  return prv_done(&r);
}

bool chat_db_parse_message(const uint8_t *val, int val_len, ChatDbMessage *out) {
  Reader r = {val, val + val_len, val_len > 0};
  if (prv_read_uint(&r, 1) != CHAT_DB_VERSION) {
    return false;
  }
  out->flags = prv_read_uint(&r, 1);
  out->time = prv_read_uint(&r, 4);
  out->id = prv_read_str(&r, 1);
  out->sender = prv_read_str(&r, 1);
  out->text = prv_read_str(&r, 2);
  out->reactions = prv_read_str(&r, 1);
  out->reply_sender = prv_read_str(&r, 1);
  out->reply_text = prv_read_str(&r, 1);
  // Added later: a value without it is still a message
  out->status = r.ok && r.pos < r.end ? prv_read_str(&r, 1) : (ChatDbStr){0};
  if (r.ok && r.pos < r.end) {  // a photo
    out->image_token = prv_read_str(&r, 1);
    out->image_width = prv_read_uint(&r, 2);
    out->image_height = prv_read_uint(&r, 2);
  } else {
    out->image_token = (ChatDbStr){0};
    out->image_width = out->image_height = 0;
  }
  return prv_done(&r);
}

static bool prv_key_valid(const uint8_t *key, int key_len) {
  if (key_len < 1) {
    return false;
  }
  switch (key[0]) {
    case CHAT_DB_KIND_CHAT:
      return key_len == 1 + CHAT_DB_CHAT_KEY_LEN;
    case CHAT_DB_KIND_MESSAGE:
      return key_len == 1 + CHAT_DB_CHAT_KEY_LEN + CHAT_DB_MESSAGE_KEY_LEN;
    case CHAT_DB_KIND_FEATURES:
      return key_len == 2;
    case CHAT_DB_KIND_FAVORITE:
      return key_len == 1 + CHAT_DB_CHAT_KEY_LEN;
    case CHAT_DB_KIND_META:
    case CHAT_DB_KIND_HOLD:
      return key_len == 1;
    default:
      return false;
  }
}

static bool prv_record_valid(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  if (!prv_key_valid(key, key_len)) {
    return false;
  }
  switch (key[0]) {
    case CHAT_DB_KIND_CHAT: {
      ChatDbChat chat;
      return chat_db_parse_chat(val, val_len, &chat);
    }
    case CHAT_DB_KIND_MESSAGE: {
      ChatDbMessage message;
      return chat_db_parse_message(val, val_len, &message);
    }
    case CHAT_DB_KIND_FEATURES: {
      ChatDbStr features;
      return chat_db_parse_features(val, val_len, &features);
    }
    case CHAT_DB_KIND_FAVORITE: {
      ChatDbFavorite favorite;
      return chat_db_parse_favorite(val, val_len, &favorite);
    }
    case CHAT_DB_KIND_HOLD: {
      ChatDbHold hold;
      return chat_db_parse_hold(val, val_len, &hold);
    }
    default: {
      ChatDbMeta meta;
      return chat_db_parse_meta(val, val_len, &meta);
    }
  }
}

//////////////////////
// Settings helpers
//////////////////////

static int prv_lock_mutex_and_open_file(void) {
  pbl_mutex_lock(&s_chat_db.mutex, PBL_FOREVER);
  int rv = pbl_settings_open_growable(&s_chat_db.settings_file, SETTINGS_FILE_NAME,
                                      SETTINGS_FILE_SIZE, PBL_KIB(4));
  if (rv != 0) {
    pbl_mutex_unlock(&s_chat_db.mutex);
  }
  return rv;
}

static void prv_close_file_and_unlock_mutex(void) {
  pbl_settings_close(&s_chat_db.settings_file);
  pbl_mutex_unlock(&s_chat_db.mutex);
}

typedef struct {
  ChatDbEachCb cb;
  void *context;
} EachContext;

static bool prv_each(struct pbl_settings_file *file, struct pbl_settings_record *info,
                     void *context) {
  EachContext *each = context;
  if (info->key_len == 0 || info->val_len == 0) {
    return true;
  }
  uint8_t *buf = pbl_malloc(info->key_len + info->val_len);
  if (!buf) {
    return false;
  }
  pbl_settings_read_key(file, buf, info->key_len);
  pbl_settings_read_val(file, buf + info->key_len, info->val_len);
  const bool more =
      each->cb(buf, info->key_len, buf + info->key_len, info->val_len, each->context);
  pbl_free(buf);
  return more;
}

void chat_db_each(ChatDbEachCb cb, void *context) {
  if (prv_lock_mutex_and_open_file() != 0) {
    return;
  }
  EachContext each = {cb, context};
  pbl_settings_each(&s_chat_db.settings_file, prv_each, &each);
  prv_close_file_and_unlock_mutex();
}

/////////////////////////
// Blob DB API
/////////////////////////

void chat_db_init(void) {
  memset(&s_chat_db, 0, sizeof(s_chat_db));
  pbl_mutex_init(&s_chat_db.mutex);
}

bool chat_db_has_meta(void) {
  struct pbl_fs_dirent entry;
  const uint8_t key = CHAT_DB_KIND_META;
  // Held across both (it's recursive), so a flush between them can't have it recreated
  pbl_mutex_lock(&s_chat_db.mutex, PBL_FOREVER);
  const bool has = pbl_fs_stat(SETTINGS_FILE_NAME, &entry) == 0 &&  // opening would create it
                   chat_db_get_len(&key, sizeof(key)) > 0;
  pbl_mutex_unlock(&s_chat_db.mutex);
  return has;
}

int chat_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  if (!prv_record_valid(key, key_len, val, val_len)) {
    return -EINVAL;
  }
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_set(&s_chat_db.settings_file, key, key_len, val, val_len);
  prv_close_file_and_unlock_mutex();
  return rv;
}

int chat_db_get_len(const uint8_t *key, int key_len) {
  if (!prv_key_valid(key, key_len)) {
    return 0;
  }
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_get_len(&s_chat_db.settings_file, key, key_len);
  prv_close_file_and_unlock_mutex();
  return rv;
}

int chat_db_read(const uint8_t *key, int key_len, uint8_t *val_out, int val_out_len) {
  if (!prv_key_valid(key, key_len) || val_out == nullptr) {
    return -EINVAL;
  }
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_get(&s_chat_db.settings_file, key, key_len, val_out, val_out_len);
  prv_close_file_and_unlock_mutex();
  return rv;
}

static void prv_avatar_path(char *out, const uint8_t *chat_key) {
  static const char digits[] = "0123456789abcdef";
  char *p = out + strlen(strcpy(out, "/" AVATAR_FILE_PREFIX));
  for (int i = 0; i < CHAT_DB_CHAT_KEY_LEN; i++) {
    *p++ = digits[chat_key[i] >> 4];
    *p++ = digits[chat_key[i] & 0xF];
  }
  *p = '\0';
}

int chat_db_delete(const uint8_t *key, int key_len) {
  if (!prv_key_valid(key, key_len)) {
    return -EINVAL;
  }
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_delete(&s_chat_db.settings_file, key, key_len);
  prv_close_file_and_unlock_mutex();
  return rv;
}

static int prv_remove_avatars(void) {
  struct pbl_fs_dirent *entry = pbl_malloc(sizeof(*entry));
  char *path = pbl_malloc(sizeof("/") + PBL_FS_NAME_MAX);
  struct pbl_fs_dir dir;
  int rv = entry && path ? pbl_fs_opendir(&dir, "/") : -ENOMEM;
  if (rv == 0) {
    while ((rv = pbl_fs_readdir(&dir, entry)) == 0 && entry->name[0] != '\0') {
      if (strncmp(entry->name, AVATAR_FILE_PREFIX, strlen(AVATAR_FILE_PREFIX)) == 0) {
        strcpy(path, "/");
        strcat(path, entry->name);
        rv = pbl_fs_unlink(path);
        if (rv != 0 && rv != -ENOENT) {
          break;
        }
        rv = 0;
      }
    }
    pbl_fs_closedir(&dir);
  }
  pbl_free(path);
  pbl_free(entry);
  return rv;
}

int chat_db_flush(void) {
  pbl_mutex_lock(&s_chat_db.mutex, PBL_FOREVER);
  pbl_free(s_chat_db.avatars);
  s_chat_db.avatars = nullptr;
  s_chat_db.avatar_count = 0;
  int rv = pbl_fs_unlink(SETTINGS_FILE_NAME);
  rv = rv == -ENOENT ? 0 : rv;  // nothing written yet is already empty
  const int avatars_rv = prv_remove_avatars();
  pbl_mutex_unlock(&s_chat_db.mutex);
  return rv ? rv : avatars_rv;
}

static int prv_hex_digit(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

static bool prv_avatar_key(uint8_t *key, const char *name) {
  name += strlen(AVATAR_FILE_PREFIX);
  if (strlen(name) != CHAT_DB_CHAT_KEY_LEN * 2) {
    return false;
  }
  for (int i = 0; i < CHAT_DB_CHAT_KEY_LEN; i++) {
    const int hi = prv_hex_digit(name[2 * i]);
    const int lo = prv_hex_digit(name[2 * i + 1]);
    if (hi < 0 || lo < 0) {
      return false;
    }
    key[i] = (hi << 4) | lo;
  }
  return true;
}

static int prv_avatar_saved(const uint8_t *key, size_t file_size, uint32_t *saved) {
  *saved = 0;
  if (file_size <= sizeof(AvatarHeader)) {
    return 0;
  }
  char path[AVATAR_PATH_LEN];
  prv_avatar_path(path, key);
  struct pbl_fs_file file;
  const int rv = pbl_fs_open(&file, path, PBL_FS_O_READ);
  if (rv == -EBUSY) {
    *saved = UINT32_MAX;
    return 0;
  }
  if (rv == -EMFILE || rv == -ENOMEM) {
    return rv;
  }
  if (rv == 0) {
    AvatarHeader header;
    if (pbl_fs_read(&file, &header, sizeof(header)) == sizeof(header)) {
      *saved = header.saved;
    }
    pbl_fs_close(&file);
  }
  return 0;
}

static int prv_load_avatars(void) {
  if (s_chat_db.avatars) {
    return 0;
  }
  AvatarEntry *avatars = pbl_malloc(sizeof(*avatars) * AVATAR_MAX_FILES);
  struct pbl_fs_dirent *entry = pbl_malloc(sizeof(*entry));
  struct pbl_fs_dir dir;
  int rv = avatars && entry ? pbl_fs_opendir(&dir, "/") : -ENOMEM;
  int count = 0;
  if (rv == 0) {
    while (count < AVATAR_MAX_FILES && (rv = pbl_fs_readdir(&dir, entry)) == 0 &&
           entry->name[0] != '\0') {
      AvatarEntry *e = &avatars[count];
      if (strncmp(entry->name, AVATAR_FILE_PREFIX, strlen(AVATAR_FILE_PREFIX)) != 0 ||
          !prv_avatar_key(e->key, entry->name)) {
        continue;
      }
      rv = prv_avatar_saved(e->key, entry->size, &e->saved);
      if (rv != 0) {
        break;
      }
      count++;
    }
    pbl_fs_closedir(&dir);
  }
  pbl_free(entry);
  if (rv != 0) {
    pbl_free(avatars);
    return rv;
  }
  s_chat_db.avatars = avatars;
  s_chat_db.avatar_count = count;
  return 0;
}

static AvatarEntry *prv_find_avatar(const uint8_t *key) {
  for (int i = 0; i < s_chat_db.avatar_count; i++) {
    if (memcmp(s_chat_db.avatars[i].key, key, CHAT_DB_CHAT_KEY_LEN) == 0) {
      return &s_chat_db.avatars[i];
    }
  }
  return nullptr;
}

static void prv_forget_avatar(AvatarEntry *e) {
  if (e) {
    *e = s_chat_db.avatars[--s_chat_db.avatar_count];
  }
}

// Below the cap, by removing the picture saved longest ago (an unreadable one first)
static int prv_make_avatar_room(void) {
  int rv = prv_load_avatars();
  while (rv == 0 && s_chat_db.avatar_count >= AVATAR_MAX_FILES) {
    AvatarEntry *oldest = &s_chat_db.avatars[0];
    for (int i = 1; i < s_chat_db.avatar_count; i++) {
      if (s_chat_db.avatars[i].saved < oldest->saved) {
        oldest = &s_chat_db.avatars[i];
      }
    }
    if (oldest->saved == UINT32_MAX) {
      return -EBUSY;
    }
    char path[AVATAR_PATH_LEN];
    prv_avatar_path(path, oldest->key);
    struct pbl_fs_file file;
    rv = pbl_fs_open(&file, path, PBL_FS_O_READ);  // PFS panics unlinking an open file
    if (rv == -EBUSY) {
      oldest->saved = UINT32_MAX;
      rv = 0;
      continue;
    }
    if (rv == -EMFILE || rv == -ENOMEM) {
      return rv;
    }
    if (rv == 0) {
      pbl_fs_close(&file);
    }
    rv = pbl_fs_unlink(path);
    if (rv == 0 || rv == -ENOENT) {
      rv = 0;
      prv_forget_avatar(oldest);
    }
  }
  return rv;
}

int chat_db_avatar_write(const uint8_t *chat_key, uint8_t size, uint32_t now,
                         const uint8_t *data, int len) {
  if (!chat_key || size == 0 || !data || len <= 0) {
    return -EINVAL;
  }
  char path[AVATAR_PATH_LEN];
  prv_avatar_path(path, chat_key);
  const AvatarHeader header = {.saved = now, .size = size};
  uint8_t row_key[1 + CHAT_DB_CHAT_KEY_LEN] = {CHAT_DB_KIND_CHAT};
  memcpy(&row_key[1], chat_key, CHAT_DB_CHAT_KEY_LEN);
  struct pbl_fs_file file;
  pbl_mutex_lock(&s_chat_db.mutex, PBL_FOREVER);
  int rv = chat_db_get_len(row_key, sizeof(row_key)) > 0 ? 0 : -ENOENT;
  struct pbl_fs_dirent existing;
  const bool is_new = rv == 0 && pbl_fs_stat(path, &existing) != 0;
  if (is_new) {
    rv = prv_load_avatars();  // before the new file is in the listing
  }
  bool opened = false;
  if (rv == 0) {
    rv = pbl_fs_open(&file, path, PBL_FS_O_REPLACE | PBL_FS_O_CREATE);
    opened = rv == 0;
  }
  if (rv == 0) {
    rv = pbl_fs_truncate(&file, sizeof(header) + len);
  }
  if (rv == 0 && is_new) {
    rv = prv_make_avatar_room();  // once the new picture has its space
  }
  if (rv == 0 && pbl_fs_write(&file, &header, sizeof(header)) != sizeof(header)) {
    rv = -EIO;
  }
  if (rv == 0 && pbl_fs_write(&file, data, len) != len) {
    rv = -EIO;
  }
  if (opened && rv != 0) {
    pbl_fs_discard(&file);  // the current picture, if any, stays
  } else if (opened) {
    rv = pbl_fs_close(&file);
    AvatarEntry *e = prv_find_avatar(chat_key);
    if (rv != 0) {
      pbl_fs_unlink(path);  // a part-written picture would decode as garbage
      prv_forget_avatar(e);
    } else if (e) {
      e->saved = now;
    } else if (s_chat_db.avatars && s_chat_db.avatar_count < AVATAR_MAX_FILES) {
      e = &s_chat_db.avatars[s_chat_db.avatar_count++];
      memcpy(e->key, chat_key, CHAT_DB_CHAT_KEY_LEN);
      e->saved = now;
    }
  }
  pbl_mutex_unlock(&s_chat_db.mutex);
  return rv;
}

int chat_db_avatar_read(const uint8_t *chat_key, uint8_t size, uint32_t not_before,
                        uint8_t *buf, int buf_len) {
  if (!chat_key) {
    return -EINVAL;
  }
  char path[AVATAR_PATH_LEN];
  prv_avatar_path(path, chat_key);
  struct pbl_fs_file file;
  pbl_mutex_lock(&s_chat_db.mutex, PBL_FOREVER);
  int rv = pbl_fs_open(&file, path, PBL_FS_O_READ);
  if (rv == 0) {
    AvatarHeader header;
    const off_t file_size = pbl_fs_size(&file);
    const int len = file_size - (off_t)sizeof(header);
    if (len <= 0 || pbl_fs_read(&file, &header, sizeof(header)) != sizeof(header)) {
      rv = -EIO;
    } else if (header.size != size || header.saved < not_before) {
      rv = -ENOENT;
    } else if (!buf) {
      rv = len;
    } else if (buf_len < len) {
      rv = -ENOBUFS;
    } else {
      rv = pbl_fs_read(&file, buf, len) == len ? len : -EIO;
    }
    pbl_fs_close(&file);
  }
  pbl_mutex_unlock(&s_chat_db.mutex);
  return rv;
}

int chat_db_compact(void) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_compact(&s_chat_db.settings_file);
  prv_close_file_and_unlock_mutex();
  return rv;
}

// The text is all of line[0, n), or follows a sender's "Name: " there
static bool prv_ends_line(ChatDbStr text, const char *line, size_t n) {
  if (text.len > n || memcmp(&line[n - text.len], text.str, text.len) != 0) {
    return false;
  }
  const size_t before = n - text.len;
  return before == 0 || (before >= 2 && line[before - 1] == ' ' && line[before - 2] == ':');
}

// The line, cut short (n bytes, its "…" already dropped), starts the text, or does after a
// sender's "Name: "; enough of it to tell (8 bytes)
static bool prv_starts_text(ChatDbStr text, const char *line, size_t n) {
  const char *colon = memchr(line, ':', n);
  const size_t starts[] = {0, (colon && colon + 1 < line + n && colon[1] == ' ') ? (size_t)(colon - line) + 2 : n};
  for (size_t i = 0; i < 2; i++) {
    const size_t len = n - starts[i];
    if (len >= 8 && len < text.len && memcmp(text.str, &line[starts[i]], len) == 0) {
      return true;
    }
  }
  return false;
}

static bool prv_line_shows(ChatDbStr text, const char *line, size_t n) {
  // A cut-short line ends in "…" (and maybe spaces)
  bool cut = false;
  while (n && (line[n - 1] == ' ' || (n >= 3 && memcmp(&line[n - 3], "\xe2\x80\xa6", 3) == 0))) {
    if (line[n - 1] != ' ') {
      cut = true;
      n -= 2;
    }
    n--;
  }
  return n && (prv_ends_line(text, line, n) || (cut && prv_starts_text(text, line, n)));
}

bool chat_db_text_in_notification(ChatDbStr text, const char *body) {
  if (!body || !text.len) {
    return false;
  }
  if (prv_line_shows(text, body, strlen(body))) {
    return true;
  }
  const char *last = strrchr(body, '\n');
  return last && prv_line_shows(text, last + 1, strlen(last + 1));
}

bool chat_db_is_held(const char *app_id, size_t app_id_len, uint32_t now) {
  static const uint8_t key[] = {CHAT_DB_KIND_HOLD};
  const int len = chat_db_get_len(key, sizeof(key));
  if (len <= 0 || len > 256 || !app_id_len) {
    return false;
  }
  uint8_t val[len];
  ChatDbHold hold;
  if (chat_db_read(key, sizeof(key), val, len) != 0 || !chat_db_parse_hold(val, len, &hold) ||
      now >= hold.until) {
    return false;
  }
  for (const char *p = hold.apps.str, *end = hold.apps.str + hold.apps.len; p < end;) {
    const char *comma = memchr(p, ',', end - p);
    const char *item_end = comma ? comma : end;
    if ((size_t)(item_end - p) == app_id_len && memcmp(p, app_id, app_id_len) == 0) {
      return true;
    }
    p = item_end + 1;
  }
  return false;
}
