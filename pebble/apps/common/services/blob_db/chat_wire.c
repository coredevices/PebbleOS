/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#include <string.h>

#include <pbl/util/byteorder.h>

#include <pebble/services/blob_db/api.h>
#include <pebble/services/chat_wire.h>

static bool prv_take(ChatBytes *src, size_t n, ChatBytes *out) {
  if (n > src->size)
    return false;
  *out = (ChatBytes){src->data, n};
  src->data += n;
  src->size -= n;
  return true;
}

static uint16_t prv_u16(const uint8_t *p) {
  return p[0] | (p[1] << 8);
}

// Protocol strings are length delimited and need not have a terminator.
static bool prv_text(ChatBytes b) {
  while (b.size) {
    uint8_t c = *b.data++;
    --b.size;
    if (!c)
      return false;
    if (c < 0x80)
      continue;
    if (c < 0xc2 || c > 0xf4)
      return false;
    size_t n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    if (b.size < n || (c == 0xe0 && *b.data < 0xa0) || (c == 0xed && *b.data >= 0xa0) ||
        (c == 0xf0 && *b.data < 0x90) || (c == 0xf4 && *b.data >= 0x90))
      return false;
    while (n--) {
      if ((*b.data++ & 0xc0) != 0x80)
        return false;
      --b.size;
    }
  }
  return true;
}

static bool prv_photos(ChatBytes b) {
  ChatBytes field;
  if (!prv_take(&b, 1, &field) || field.data[0] > 5)
    return false;
  unsigned count = field.data[0];
  for (unsigned i = 0; i < count; i++) {
    if (!prv_take(&b, 1, &field) || field.data[0] < 4 || !prv_take(&b, field.data[0], &field) ||
        !prv_u16(field.data) || !prv_u16(field.data + 2))
      return false;
  }
  return true;
}

static bool prv_attributes(ChatBytes b, ChatRecord *out, size_t body_limit) {
  ChatBytes hdr, val;
  if (!prv_take(&b, 1, &hdr))
    return false;
  unsigned count = hdr.data[0];
  while (count--) {
    if (!prv_take(&b, 3, &hdr) || !prv_take(&b, prv_u16(hdr.data + 1), &val))
      return false;
    switch (hdr.data[0]) {
      case ChatTitle:
        if (val.size > 64 || !prv_text(val))
          return false;
        out->title = val;
        break;
      case ChatSender:
        if (val.size > 64 || !prv_text(val))
          return false;
        out->sender = val;
        break;
      case ChatBody:
        if (val.size > body_limit || !prv_text(val))
          return false;
        out->body = val;
        break;
      case ChatContact:
        if (val.size != 16)
          return false;
        out->contact = val;
        break;
      case ChatAvatar:
        if (val.size != 4)
          return false;
        out->avatar = val;
        break;
      case ChatIcon:
        if (val.size != 1)
          return false;
        out->icon = val.data[0];
        break;
      case ChatActions:
        if (!val.size || val.data[0] >= val.size)
          return false;
        out->actions = 0;
        for (unsigned i = 1; i <= val.data[0]; i++) {
          if (val.data[i] < 8)
            out->actions |= 1 << val.data[i];
        }
        break;
      case ChatReactions:
        if (val.size > 64 || !prv_text(val))
          return false;
        out->reactions = val;
        break;
      case ChatQuote:
        if (val.size > 64 || !prv_text(val))
          return false;
        out->quote = val;
        break;
      case ChatPhotos:
        if (!prv_photos(val))
          return false;
        out->photos = val;
        break;
    }
  }
  return true;
}

static bool prv_record(uint8_t db, ChatBytes b, ChatRecord *out, size_t body_limit) {
  *out = (ChatRecord){};
  ChatBytes h;
  if (!b.data || !b.size || !b.data[0])
    return false;
  switch (db) {
    case BlobDBIdChats:
      if (!prv_take(&b, 5, &h))
        return false;
      out->network = h.data[1];
      out->flags = h.data[2];
      out->unread = prv_u16(h.data + 3);
      break;
    case BlobDBIdChatMessages:
      if (!prv_take(&b, 26, &h))
        return false;
      out->chat = (ChatBytes){h.data + 1, 16};
      out->time = (int64_t)pbl_get_le64(h.data + 17);
      out->flags = h.data[25];
      break;
    case BlobDBIdNetworks:
      if (!prv_take(&b, 1, &h))
        return false;
      break;
    default:
      return false;
  }
  if (!prv_attributes(b, out, body_limit))
    return false;
  if (db == BlobDBIdChatMessages)
    return out->body.size || (out->photos.size && out->photos.data[0]);
  return out->title.size && (db != BlobDBIdNetworks || out->title.size <= 32);
}

bool chat_decode_record(uint8_t db, ChatBytes b, ChatRecord *out) {
  return prv_record(db, b, out, 512);
}

bool chat_next_row(ChatBytes *rows, ChatBytes *uuid, ChatBytes *record) {
  ChatBytes len;
  return prv_take(rows, 2, &len) && prv_take(rows, prv_u16(len.data), record) &&
         prv_take(record, 16, uuid);
}

bool chat_decode_reply(ChatBytes b, ChatReply *out) {
  ChatBytes h, key, row;
  ChatRecord attrs = {};
  if (!b.data || b.size > ChatMaxReply || !prv_take(&b, 4, &h) || !h.data[1] ||
      !prv_u16(h.data + 2))
    return false;
  *out = (ChatReply){.command = h.data[0], .id = prv_u16(h.data + 2)};
  switch (out->command) {
    case ChatResult:
      if (!prv_take(&b, 1, &h))
        return false;
      out->status = h.data[0] <= ChatPermission ? h.data[0] : ChatFailed;
      break;
    case ChatOpen:
      if (!prv_take(&b, 16, &key) || !prv_take(&b, 2, &h) || !prv_take(&b, prv_u16(h.data), &row) ||
          !chat_decode_record(BlobDBIdChats, row, &attrs))
        return false;
      out->open_id = key;
      out->rows = row;
      out->count = 1;
      break;
    case ChatMessages:
    case ChatChats:
      if (out->command == ChatMessages) {
        if (!prv_take(&b, 1, &h))
          return false;
        if (h.data[0] > 1)
          return false;
        out->more = h.data[0] != 0;
      }
      if (!prv_take(&b, 1, &h))
        return false;
      out->count = h.data[0];
      if ((out->command == ChatChats && out->count > 20) || (!out->count && out->more))
        return false;
      out->rows = b;
      for (unsigned i = 0; i < out->count; i++) {
        if (!chat_next_row(&b, &key, &row) ||
            !prv_record(out->command == ChatChats ? BlobDBIdChats : BlobDBIdChatMessages, row,
                        &attrs, 2044))
          return false;
      }
      out->rows.size -= b.size;
      break;
    default:
      return false;
  }
  attrs = (ChatRecord){};
  if (!prv_attributes(b, &attrs, 512))
    return false;
  if (out->command == ChatOpen && !attrs.body.data)
    return false;
  out->draft = attrs.body;
  return true;
}

bool chat_decode_message(ChatBytes bytes, ChatRecord *out, bool full_text) {
  return prv_record(BlobDBIdChatMessages, bytes, out, full_text ? ChatMaxReply : ChatMaxBody);
}

static bool prv_string(uint8_t **cursor, uint8_t *end, uint8_t id, const char *s, bool cut) {
  if (!s || end - *cursor < 3) {
    return false;
  }
  size_t len = strlen(s);
  size_t room = end - *cursor - 3;
  if (len > room) {
    if (!cut) {
      return false;
    }
    len = room;
    while (len && ((uint8_t)s[len] & 0xc0) == 0x80) {
      --len;
    }
  }
  if (!prv_text((ChatBytes){(const uint8_t *)s, len})) {
    return false;
  }
  *(*cursor)++ = id;
  pbl_put_le16(len, *cursor);
  *cursor += 2;
  memcpy(*cursor, s, len);
  *cursor += len;
  return true;
}

size_t chat_encode_request(uint8_t *buf, uint16_t id, const ChatRequest *r) {
  if ((r->command == ChatNotificationPosted) != (id == 0)) {
    return 0;
  }
  uint8_t *end = buf + ChatMaxRequest;
  uint8_t *p = buf;
  *p++ = r->command;
  *p++ = 1;
  pbl_put_le16(id, p);
  p += 2;
  switch (r->command) {
    case ChatAppOpened:
      *p++ = 0;
      break;
    case ChatGetMessages:
      if (!r->count) {
        return 0;
      }
      memcpy(p, &r->target, UUID_SIZE);
      pbl_put_le64(r->time, p + 16);
      memcpy(p + 24, &r->message, UUID_SIZE);
      p += 40;
      *p++ = r->count;
      *p++ = 0;
      break;
    case ChatGetFullText:
      memcpy(p, &r->message, UUID_SIZE);
      p += 16;
      *p++ = 0;
      break;
    case ChatSend:
      memcpy(p, &r->message, UUID_SIZE);
      p += 16;
      *p++ = r->contact;
      memcpy(p, &r->target, UUID_SIZE);
      p += 16;
      uint8_t *count = p++;
      *count = 1;
      if (!r->body || !*r->body || !prv_string(&p, end, ChatBody, r->body, false)) {
        return 0;
      }
      if (!uuid_is_invalid(&r->reply_to) && !uuid_is_system(&r->reply_to) &&
          end - p >= 3 + UUID_SIZE) {
        *count = 2;
        *p++ = ChatReplyTo;
        pbl_put_le16(UUID_SIZE, p);
        memcpy(p + 2, &r->reply_to, UUID_SIZE);
        p += 2 + UUID_SIZE;
      }
      break;
    case ChatSearch:
      *p++ = 1;
      if (!prv_string(&p, end, ChatTitle, r->title, false)) {
        return 0;
      }
      break;
    case ChatFind:
      pbl_put_le64(r->time, p);
      p += 8;
      *p++ = 4;
      if (!prv_string(&p, end, ChatAppId, r->app_id, false) ||
          !prv_string(&p, end, ChatTitle, r->title, false) ||
          !prv_string(&p, end, ChatSubtitle, r->subtitle, false) ||
          !prv_string(&p, end, ChatBody, r->body, true)) {
        return 0;
      }
      break;
    case ChatNotificationPosted:
      *p++ = 1;
      if (!r->app_id || strcmp(r->app_id, "com.apple.MobileSMS") ||
          !prv_string(&p, end, ChatAppId, r->app_id, false)) {
        return 0;
      }
      break;
    case ChatAct:
      *p++ = r->action;
      memcpy(p, &r->target, UUID_SIZE);
      memcpy(p + 16, &r->message, UUID_SIZE);
      p += 32;
      *p++ = r->body != nullptr;
      if (r->body && !prv_string(&p, end, ChatBody, r->body, false)) {
        return 0;
      }
      break;
    case ChatWords:
      *p++ = 3;
      if (!prv_string(&p, end, ChatTitle, r->title, false) ||
          !prv_string(&p, end, ChatSubtitle, r->subtitle, false) ||
          !prv_string(&p, end, ChatBody, r->body, false)) {
        return 0;
      }
      break;
    case ChatGifs:
      memcpy(p, &r->target, UUID_SIZE);
      p += 16;
      *p++ = 1;
      if (!prv_string(&p, end, ChatTitle, r->title, false)) {
        return 0;
      }
      break;
    default:
      return 0;
  }
  return p - buf;
}
