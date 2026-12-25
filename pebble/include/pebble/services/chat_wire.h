/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/util/uuid.h>

enum ChatCommand {
  ChatAppOpened = 1,
  ChatGetMessages,
  ChatGetFullText,
  ChatSend,
  ChatSearch,
  ChatFind,
  ChatNotificationPosted,
  ChatMessages = 0x81,
  ChatChats,
  ChatResult,
  ChatOpen
};

enum ChatAttribute {
  ChatTitle = 1,
  ChatSubtitle = 2,
  ChatBody = 3,
  ChatSender = 12,
  ChatAppId = 32,
  ChatIcon = 54,
  ChatActions,
  ChatContact,
  ChatAvatar,
  ChatPhotos,
  ChatId
};

enum ChatStatus {
  ChatOk,
  ChatUnsupported,
  ChatNotFound,
  ChatFailed,
  ChatSetup,
  ChatPermission,
  ChatDisconnected,
  ChatTimeout
};

typedef struct {
  const uint8_t *data;
  size_t size;
} ChatBytes;

// Views borrow the original packet or record.
typedef struct {
  ChatBytes title, sender, body, contact, avatar, photos, chat;
  int64_t time;
  uint16_t unread;
  uint8_t flags, network, icon;
} ChatRecord;

typedef struct {
  uint8_t command, count, status;
  uint16_t id;
  bool more;
  ChatBytes rows, draft, open_id;
} ChatReply;

bool chat_decode_record(uint8_t db, ChatBytes bytes, ChatRecord *out);
bool chat_decode_reply(ChatBytes bytes, ChatReply *out);
bool chat_next_row(ChatBytes *rows, ChatBytes *uuid, ChatBytes *record);

enum {
  ChatMaxRequest = 656,
  ChatMaxReply = 2044,
  ChatMaxBody = 512,
  ChatMaxSend = 615,
  ChatCanSend = 2,
  ChatOutgoing = 1,
  ChatTruncated = 2,
};

typedef struct {
  uint8_t command, count;
  // GetFullText uses target locally to validate the chat of the returned message.
  Uuid target, message;
  bool contact;
  int64_t time;
  const char *app_id, *title, *subtitle, *body;
} ChatRequest;

// Returns zero if invalid. The caller supplies ChatMaxRequest bytes.
size_t chat_encode_request(uint8_t *buf, uint16_t id, const ChatRequest *request);
bool chat_decode_message(ChatBytes bytes, ChatRecord *out, bool full_text);
