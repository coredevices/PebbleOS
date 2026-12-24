/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/units.h>

#include <pebble/services/blob_db/chat_db.h>
#include <pebble/services/blob_db/util.h>

// One open file at a time. Never call into the UI while holding the lock.
static PBL_MUTEX_DEFINE(s_lock);
// Serialize cross-file invalidation with a late image delivery. Take before s_lock.
static PBL_MUTEX_DEFINE(s_avatar_lock);
static struct pbl_settings_file s_file;
static const struct {
  const char *path;
  int capacity;
  int key_len;
} s_stores[] = {
  [BlobDBIdChats] = {"/chats", PBL_KIB(8), UUID_SIZE},
  [BlobDBIdChatMessages] = {"/chatmsgs", PBL_KIB(160), UUID_SIZE},
  [BlobDBIdNetworks] = {"/chatnets", PBL_KIB(4), 1},
  [NumBlobDBs] = {"/chatavatars", PBL_KIB(48), UUID_SIZE},
};

static int prv_open(int db) {
  return blob_db_util_settings_open(&s_lock, &s_file, s_stores[db].path, s_stores[db].capacity,
                                    PBL_KIB(4));
}
static void prv_close(void) {
  blob_db_util_settings_close(&s_lock, &s_file);
}
static bool prv_valid(BlobDBId db, const void *key, int len) {
  return db >= BlobDBIdChats && db <= BlobDBIdNetworks && key && len == s_stores[db].key_len;
}
int chat_db_insert(BlobDBId db, const uint8_t *key, int key_len, const uint8_t *val, int len) {
  ChatRecord view;
  if (!prv_valid(db, key, key_len) || len <= 0 || len > ChatMaxReply ||
      !chat_decode_record(db, (ChatBytes){val, len}, &view))
    return -EINVAL;
  int ret = prv_open(db);
  if (!ret) {
    ret = pbl_settings_set(&s_file, key, key_len, val, len);
    prv_close();
  }
  return ret;
}
int chat_db_length(BlobDBId db, const uint8_t *key, int key_len) {
  if (!prv_valid(db, key, key_len))
    return -EINVAL;
  int ret = prv_open(db);
  if (!ret) {
    ret = pbl_settings_get_len(&s_file, key, key_len);
    prv_close();
  }
  return ret;
}
int chat_db_read(BlobDBId db, const uint8_t *key, int key_len, uint8_t *val, int len) {
  if (!prv_valid(db, key, key_len) || !val || len <= 0)
    return -EINVAL;
  int ret = prv_open(db);
  if (!ret) {
    ret = pbl_settings_get(&s_file, key, key_len, val, len);
    prv_close();
  }
  return ret;
}
int chat_db_load(BlobDBId db, const void *key, void *buf, size_t capacity) {
  int n = db == BlobDBIdNetworks ? 1 : UUID_SIZE;
  if (!prv_valid(db, key, n) || !buf)
    return -EINVAL;
  int ret = prv_open(db);
  if (!ret) {
    size_t len = pbl_settings_get_len(&s_file, key, n);
    ret = !len ? -ENOENT : len > capacity ? -ENOSPC : pbl_settings_get(&s_file, key, n, buf, len);
    if (!ret)
      ret = len;
    prv_close();
  }
  return ret;
}
static bool prv_has_avatar_cache(BlobDBId db) {
#ifdef CONFIG_PLATFORM_FLINT
  return false;
#else
  return db == BlobDBIdChats;
#endif
}

int chat_db_delete(BlobDBId db, const uint8_t *key, int key_len) {
  if (!prv_valid(db, key, key_len))
    return -EINVAL;
  if (prv_has_avatar_cache(db))
    pbl_mutex_lock(&s_avatar_lock, PBL_FOREVER);
  int ret = prv_open(db);
  if (!ret) {
    ret = pbl_settings_delete(&s_file, key, key_len);
    prv_close();
    if (!ret && prv_has_avatar_cache(db) && !prv_open(NumBlobDBs)) {
      pbl_settings_delete(&s_file, key, key_len);
      prv_close();
    }
  }
  if (prv_has_avatar_cache(db))
    pbl_mutex_unlock(&s_avatar_lock);
  return ret;
}
int chat_db_flush(BlobDBId db) {
  if (db < BlobDBIdChats || db > BlobDBIdNetworks)
    return -EINVAL;
  if (prv_has_avatar_cache(db))
    pbl_mutex_lock(&s_avatar_lock, PBL_FOREVER);
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  int ret = pbl_fs_unlink(s_stores[db].path);
  if (prv_has_avatar_cache(db)) {
    int avatars = pbl_fs_unlink(s_stores[NumBlobDBs].path);
    if (avatars && avatars != -ENOENT)
      ret = avatars;
  }
  pbl_mutex_unlock(&s_lock);
  if (prv_has_avatar_cache(db))
    pbl_mutex_unlock(&s_avatar_lock);
  return ret == -ENOENT ? 0 : ret;
}
int chat_db_compact(BlobDBId db) {
  if (db < BlobDBIdChats || db > BlobDBIdNetworks)
    return -EINVAL;
  int ret = prv_open(db);
  if (!ret) {
    ret = pbl_settings_compact(&s_file);
    prv_close();
  }
  return ret;
}

int chat_cursor_compare(const ChatCursor *a, const ChatCursor *b) {
  if (a->time != b->time)
    return a->time < b->time ? -1 : 1;
  return memcmp(&a->id, &b->id, UUID_SIZE);
}

typedef struct {
  ChatIndex *inbox;
  const Uuid *chat;
  ChatCursor *thread;
  size_t count, capacity;
} Scan;

static bool prv_chat(struct pbl_settings_file *file, struct pbl_settings_record *info,
                     void *context) {
  Scan *scan = context;
  if (info->val_len && info->key_len == UUID_SIZE) {
    ChatIndex *row = &scan->inbox[scan->count++];
    *row = (ChatIndex){};
    pbl_settings_read_key(file, &row->id, UUID_SIZE);
  }
  return scan->count < scan->capacity;
}

static bool prv_message(struct pbl_settings_file *file, struct pbl_settings_record *info,
                        void *context) {
  Scan *scan = context;
  if (info->val_len < 27 || info->key_len != UUID_SIZE)
    return true;
  uint8_t header[25];
  pbl_settings_read_val(file, header, sizeof(header));
  if (!header[0])
    return true;
  ChatCursor cursor = {.time = (int64_t)pbl_get_le64(header + 17)};
  if (scan->chat) {
    if (memcmp(header + 1, scan->chat, UUID_SIZE))
      return true;
    pbl_settings_read_key(file, &cursor.id, UUID_SIZE);
    size_t i = 0;
    while (i < scan->count && chat_cursor_compare(&scan->thread[i], &cursor) > 0)
      ++i;
    if (i < scan->capacity) {
      if (scan->count < scan->capacity)
        ++scan->count;
      memmove(scan->thread + i + 1, scan->thread + i, (scan->count - i - 1) * sizeof(cursor));
      scan->thread[i] = cursor;
    }
  } else {
    for (size_t i = 0; i < scan->count; i++) {
      ChatIndex *row = scan->inbox + i;
      if (memcmp(header + 1, &row->id, UUID_SIZE))
        continue;
      pbl_settings_read_key(file, &cursor.id, UUID_SIZE);
      if (!row->has_messages || chat_cursor_compare(&cursor, &row->newest) > 0) {
        row->newest = cursor;
        row->has_messages = true;
      }
      break;
    }
  }
  return true;
}
static int prv_scan(BlobDBId db, pbl_settings_each_cb_t cb, void *context) {
  int ret = prv_open(db);
  if (!ret) {
    ret = pbl_settings_each(&s_file, cb, context);
    prv_close();
  }
  return ret;
}

static bool prv_check_empty(struct pbl_settings_file *file, struct pbl_settings_record *info,
                            void *context) {
  bool *empty = context;
  *empty = !info->val_len;
  return *empty;
}

bool chat_db_history_empty(void) {
  bool empty = true;
  for (int db = BlobDBIdChats; db <= BlobDBIdNetworks; ++db) {
    if (prv_scan(db, prv_check_empty, &empty) || !empty)
      return false;
  }
  return true;
}

int chat_db_thread(const Uuid *chat, ChatCursor *rows, size_t capacity) {
  if (!chat || !rows || !capacity)
    return -EINVAL;
  Scan scan = {.chat = chat, .thread = rows, .capacity = capacity};
  int ret = prv_scan(BlobDBIdChatMessages, prv_message, &scan);
  return ret ? ret : (int)scan.count;
}
int chat_db_inbox(ChatIndex *rows, size_t capacity) {
  if (!rows || !capacity)
    return -EINVAL;
  Scan scan = {.inbox = rows, .capacity = capacity};
  int ret = prv_scan(BlobDBIdChats, prv_chat, &scan);
  if (ret)
    return ret;
  ret = prv_scan(BlobDBIdChatMessages, prv_message, &scan);
  if (ret)
    return ret;
  for (size_t i = 1; i < scan.count; i++) {
    ChatIndex row = rows[i];
    size_t j = i;
    while (
        j && row.has_messages &&
        (!rows[j - 1].has_messages || chat_cursor_compare(&row.newest, &rows[j - 1].newest) > 0)) {
      rows[j] = rows[j - 1];
      --j;
    }
    rows[j] = row;
  }
  return scan.count;
}

int chat_avatar_read(const Uuid *chat, uint32_t hash, void *buf, size_t len) {
  if (!len || len > PBL_SETTINGS_VAL_MAX_LEN - 4)
    return -EINVAL;
  int ret = prv_open(NumBlobDBs);
  if (ret)
    return ret;
  ret = -ENOENT;
  if (pbl_settings_get_len(&s_file, chat, UUID_SIZE) == len + 4) {
    uint8_t *value = pbl_malloc(len + 4);
    if (value && !pbl_settings_get(&s_file, chat, UUID_SIZE, value, len + 4) &&
        pbl_get_le32(value) == hash) {
      memcpy(buf, value + 4, len);
      ret = 0;
    }
    pbl_free(value);
  }
  prv_close();
  return ret;
}

void chat_avatar_write(const Uuid *chat, uint32_t hash, const void *buf, size_t len) {
  if (!len || len > PBL_SETTINGS_VAL_MAX_LEN - 4)
    return;
  uint8_t *value = pbl_malloc(len + 4);
  if (!value)
    return;
  pbl_put_le32(hash, value);
  memcpy(value + 4, buf, len);
  pbl_mutex_lock(&s_avatar_lock, PBL_FOREVER);
  if (chat_db_length(BlobDBIdChats, (const uint8_t *)chat, UUID_SIZE) > 0 &&
      !prv_open(NumBlobDBs)) {
    pbl_settings_set(&s_file, chat, UUID_SIZE, value, len + 4);
    prv_close();
  }
  pbl_mutex_unlock(&s_avatar_lock);
  pbl_free(value);
}
