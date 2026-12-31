/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "chat_images.h"

#ifndef CONFIG_PLATFORM_FLINT
#include <string.h>

#include <pbl/kernel/mutex.h>

#include <pebble/applib/app_timer.h>
#include <pebble/services/blob_db/chat_db.h>
#include <pebble/services/imaging.h>

// The Main task never holds pointers into the app heap. Transfer ownership on the app task.
#define AVATAR_FORMAT PBL_IF_COLOR_ELSE(GBitmapFormat8Bit, GBitmapFormat1Bit)

typedef struct {
  Uuid id;
  uint32_t hash;
  uint8_t index;
  GSize size;
  bool avatar;
} ImageKey;
typedef struct {
  ImageKey key;
  uint32_t frame;
  GBitmap *bitmap;
  bool attempted;
} Tile;
typedef struct {
  uint8_t token;
  bool waiting, ready;
  GBitmap *bitmap;
  ImageKey key;
  AppTimer *timer;
} Transfer;

PBL_WIRE_CHANNEL_DEFINE(chat_images_chan);
static PBL_MUTEX_DEFINE(s_lock);
static Transfer s_transfer[2];
static Tile s_tiles[8];
static uint32_t s_frame;
static struct pbl_wire_subscriber s_sub;

static bool prv_match(const ImageKey *a, const ImageKey *b) {
  return uuid_equal(&a->id, &b->id) && a->hash == b->hash && a->index == b->index &&
         a->avatar == b->avatar && a->size.w == b->size.w && a->size.h == b->size.h;
}
static void prv_destroy(Tile *t) {
  if (t->bitmap) {
    if (t->key.avatar)
      gbitmap_destroy(t->bitmap);
    else
      imaging_image_destroy(t->bitmap);
  }
  *t = (Tile){};
}
static void prv_deliver(int slot, uint8_t token, GBitmap *bitmap) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  Transfer *tr = s_transfer + slot;
  if (tr->waiting && !tr->ready && tr->token == token) {
    tr->ready = true;
    tr->bitmap = bitmap;
    bitmap = nullptr;
    pbl_wire_publish(&chat_images_chan, nullptr);
  }
  pbl_mutex_unlock(&s_lock);
  imaging_image_destroy(bitmap);
}
static void prv_avatar(uint8_t token, GBitmap *bitmap) {
  prv_deliver(0, token, bitmap);
}
static void prv_photo(uint8_t token, GBitmap *bitmap) {
  prv_deliver(1, token, bitmap);
}
static void prv_avatar_failed(uint8_t token) {
  prv_avatar(token, nullptr);
}
static void prv_photo_failed(uint8_t token) {
  prv_photo(token, nullptr);
}

static void prv_timeout(void *context) {
  Transfer *tr = context;
  tr->timer = nullptr;
  prv_deliver(tr - s_transfer, tr->token, nullptr);
}
static void prv_collect(void *data, void *context) {
  for (int i = 0; i < 2; i++) {
    Transfer *tr = s_transfer + i;
    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    if (!tr->ready) {
      pbl_mutex_unlock(&s_lock);
      continue;
    }
    GBitmap *bitmap = tr->bitmap;
    tr->bitmap = nullptr;
    tr->waiting = tr->ready = false;
    pbl_mutex_unlock(&s_lock);
    if (tr->timer)
      app_timer_cancel(tr->timer);
    tr->timer = nullptr;
    if (!bitmap)
      continue;
    GSize size = bitmap->bounds.size;
    for (size_t j = 0; j < 8; j++) {
      Tile *t = s_tiles + j;
      if (!t->frame || !prv_match(&tr->key, &t->key) || size.w != t->key.size.w ||
          size.h != t->key.size.h)
        continue;
      if (t->key.avatar) {
        if (bitmap->info.format != AVATAR_FORMAT)
          break;
        t->bitmap = gbitmap_create_blank(size, AVATAR_FORMAT);
        if (t->bitmap) {
          size_t len = bitmap->row_size_bytes * size.h;
          memcpy(t->bitmap->addr, bitmap->addr, len);
          chat_avatar_write(&t->key.id, t->key.hash, bitmap->addr, len);
        }
      } else {
        t->bitmap = bitmap;
        bitmap = nullptr;
      }
      break;
    }
    imaging_image_destroy(bitmap);
  }
  layer_mark_dirty(context);
}

void chat_images_init(Layer *layer) {
  imaging_register_handler(ImagingImageTypeChatAvatar, prv_avatar);
  imaging_register_handler(ImagingImageTypeChatPhoto, prv_photo);
  imaging_register_transfer_handlers(ImagingImageTypeChatAvatar, nullptr, prv_avatar_failed);
  imaging_register_transfer_handlers(ImagingImageTypeChatPhoto, nullptr, prv_photo_failed);
  s_sub =
      (struct pbl_wire_subscriber){.chan = &chat_images_chan, .fn = prv_collect, .context = layer};
  pbl_wire_subscribe(&s_sub);
}
void chat_images_deinit(void) {
  pbl_wire_unsubscribe(&s_sub);
  imaging_register_handler(ImagingImageTypeChatAvatar, nullptr);
  imaging_register_handler(ImagingImageTypeChatPhoto, nullptr);
  imaging_register_transfer_handlers(ImagingImageTypeChatAvatar, nullptr, nullptr);
  imaging_register_transfer_handlers(ImagingImageTypeChatPhoto, nullptr, nullptr);
  chat_images_clear();
}
void chat_images_clear(void) {
  for (int i = 0; i < 2; i++) {
    Transfer *tr = s_transfer + i;
    if (tr->timer)
      app_timer_cancel(tr->timer);
    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    imaging_image_destroy(tr->bitmap);
    *tr = (Transfer){.token = tr->token};
    pbl_mutex_unlock(&s_lock);
  }
  for (int i = 0; i < 8; i++)
    prv_destroy(s_tiles + i);
}

void chat_images_begin_frame(void) {
  ++s_frame;
  for (int i = 0; i < 8; i++) {
    Tile *t = s_tiles + i;
    if (t->frame && t->frame + 1 < s_frame)
      prv_destroy(t);
  }
}

GBitmap *chat_image(const Uuid *id, bool avatar, uint32_t hash, uint8_t index, GSize size) {
  ImageKey key = {*id, hash, index, size, avatar};
  Tile *t = nullptr;
  for (int i = 0; i < 8; i++) {
    Tile *slot = s_tiles + i;
    if (slot->frame && prv_match(&slot->key, &key)) {
      t = slot;
      break;
    }
    if (!t || slot->frame < t->frame)
      t = slot;
  }
  if (!t->frame || !prv_match(&t->key, &key)) {
    if (t->frame == s_frame)
      return nullptr;
    prv_destroy(t);
    t->key = key;
    if (avatar) {
      GBitmap *b = gbitmap_create_blank(size, AVATAR_FORMAT);
      if (b && chat_avatar_read(id, hash, b->addr, b->row_size_bytes * size.h) == 0)
        t->bitmap = b;
      else
        gbitmap_destroy(b);
    }
  }
  t->frame = s_frame;
  Transfer *tr = &s_transfer[avatar ? 0 : 1];
  if (!t->bitmap && !t->attempted && !tr->waiting && chat_connected()) {
    t->attempted = true;
    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    tr->key = key;
    tr->waiting = true;
    ++tr->token;
    pbl_mutex_unlock(&s_lock);
    tr->timer = app_timer_register(10000, prv_timeout, tr);
    if (!tr->timer ||
        !imaging_request_chat(
            avatar ? ImagingImageTypeChatAvatar : ImagingImageTypeChatPhoto, tr->token,
            PBL_IF_COLOR_ELSE(avatar ? ImagingFormat8BitColor : ImagingFormat4BitPalette,
                              ImagingFormat1Bit),
            size.w, size.h, id, index))
      prv_deliver(tr - s_transfer, tr->token, nullptr);
  }
  return t->bitmap;
}
#endif
