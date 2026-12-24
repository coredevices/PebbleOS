/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <pebble/services/blob_db/api.h>
#include <pebble/services/chat_wire.h>

typedef struct {
  Uuid id;
  int64_t time;
} ChatCursor;

typedef struct {
  Uuid id;
  ChatCursor newest;
  bool has_messages;
} ChatIndex;

// True only if Chats, ChatMessages and Networks all have no live records.
bool chat_db_history_empty(void);

// Newest first. Only the fixed headers of messages are read.
int chat_db_inbox(ChatIndex *rows, size_t capacity);
int chat_db_thread(const Uuid *chat, ChatCursor *rows, size_t capacity);
int chat_cursor_compare(const ChatCursor *a, const ChatCursor *b);

// Read a single value into caller storage. Returns its length or negative errno.
int chat_db_load(BlobDBId db, const void *key, void *buf, size_t capacity);

// Cached avatar pixels are disposable and limited to one settings value.
int chat_avatar_read(const Uuid *chat, uint32_t hash, void *buf, size_t len);
void chat_avatar_write(const Uuid *chat, uint32_t hash, const void *buf, size_t len);

int chat_db_insert(BlobDBId db, const uint8_t *key, int key_len, const uint8_t *val, int len);
int chat_db_read(BlobDBId db, const uint8_t *key, int key_len, uint8_t *val, int len);
int chat_db_length(BlobDBId db, const uint8_t *key, int key_len);
int chat_db_delete(BlobDBId db, const uint8_t *key, int key_len);
int chat_db_flush(BlobDBId db);
int chat_db_compact(BlobDBId db);
