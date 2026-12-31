/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#include "freeink.h"

#include "freeink_system.h"

#include <string.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/resource.h>
#include <resource/resource_ids.auto.h>

static PBL_MUTEX_DEFINE(s_lock);

// Keep only the masks that don't fit in Pebble's own glyph cache. Older
// watches cache just advances. This small shared ring lives under s_lock.
enum {
  COLOR_BYTES = 256,
  RECENT_COUNT = CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE ? 8 : 20,
  RECENT_BYTES = CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE ? 72 : 48,
};
static struct {
  uint32_t keys[RECENT_COUNT];
  FreeInkMetrics metrics[RECENT_COUNT];
  uint8_t masks[RECENT_COUNT][RECENT_BYTES];
  unsigned next;
} s_recent;

static_assert(sizeof(s_recent) <= 1152);
static_assert(RECENT_BYTES <= CACHE_GLYPH_SIZE);

static size_t prv_bytes(FreeInkMetrics m) {
  return ((m.width * m.height + 31) / 32) * 4;
}

static bool prv_recent(uint32_t key, FreeInkMetrics *m, uint8_t *pixels) {
  for (unsigned i = 0; i < RECENT_COUNT; ++i) {
    if (s_recent.keys[i] != key)
      continue;
    *m = s_recent.metrics[i];
    memcpy(pixels, s_recent.masks[i], prv_bytes(*m));
    return true;
  }
  return false;
}

static void prv_remember(uint32_t key, FreeInkMetrics m, const uint8_t *pixels) {
  size_t bytes = prv_bytes(m);
  if (bytes <= CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE || bytes > RECENT_BYTES)
    return;
  unsigned index = s_recent.next;
  s_recent.keys[index] = key;
  s_recent.metrics[index] = m;
  memcpy(s_recent.masks[index], pixels, bytes);
  s_recent.next = index + 1 == RECENT_COUNT ? 0 : index + 1;
}

static_assert(sizeof(GlyphHeaderData) + FI_MAX_BITMAP <= OFFSET_TABLE_MAX_SIZE);

static_assert(CACHE_GLYPH_SIZE >= COLOR_BYTES);
static_assert(CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE <= FI_MAX_BITMAP);

static uint32_t prv_key(unsigned face, Codepoint cp) {
  return 0x60000000u | ((uint32_t)face << 21) | cp;
}

// App code can measure text from read-only weights. Only the kernel can use
// the decoder scratch, mutex, recent masks and system resource reader.
PBL_SYSCALL(bool, sys_freeink_raster, (VAL, unsigned, face), (VAL, Codepoint, cp),
            (OUT_BUF, GlyphData *, glyph, sizeof(GlyphHeaderData) + FI_MAX_BITMAP)) {
  const FreeInkFace *info = freeink__face(face);
  if (!info || cp > 0x10ffff || (from_user && pebble_task_get_current() == PebbleTask_Worker))
    return false;

  const uint32_t key = prv_key(face, cp);
  FreeInkMetrics m;
  uint8_t *pixels = (uint8_t *)glyph->data;
  if (pbl_mutex_lock(&s_lock, PBL_FOREVER) != 0)
    return false;
  bool ok = prv_recent(key, &m, pixels);
  if (!ok) {
    ok = freeink__decode(face, cp, &m, pixels, info->color ? COLOR_BYTES : FI_MAX_BITMAP);
    if (ok && !info->color)
      prv_remember(key, m, pixels);
  }
  pbl_mutex_unlock(&s_lock);
  if (ok) {
    glyph->header = (GlyphHeaderData){
      .width_px = m.width,
      .height_px = m.height,
      .left_offset_px = m.left,
      .top_offset_px = m.top,
      .horiz_advance = m.advance
    };
  }
  return ok;
}

static const GlyphData *prv_resolve(FontCache *cache, unsigned face, Codepoint cp, bool bitmap) {
  const uint32_t key = prv_key(face, cp);
  LineCacheData *buffer = (LineCacheData *)cache->glyph_buffer;
  GlyphData *g = (GlyphData *)&buffer->header;
  if (cache->glyph_buffer_key == key && (!bitmap || buffer->is_bitmap_loaded))
    return g;

  // Native offset table IDs are non-negative. Reusing the union for a
  // native table automatically invalidates the preloaded mask.
  const int mask_id = -(int)key;
  GlyphData *mask = (GlyphData *)cache->wide_glyph;
  if (bitmap && cache->offset_table_id == mask_id)
    return mask;

  void *cached = keyed_circular_cache_get(&cache->line_cache, key);
  if (cached) {
    memcpy(buffer, cached, sizeof(LineCacheItem));
    cache->glyph_buffer_key = key;
    if (!bitmap || buffer->is_bitmap_loaded)
      return g;
  }

  if (!bitmap) {
    int advance = freeink__advance(face, cp);
    if (advance < 0)
      return nullptr;
    *buffer = (LineCacheData){.header.horiz_advance = (int8_t)advance};
  } else {
    cache->offset_table_id = -1;
    if (!sys_freeink_raster(face, cp, mask))
      return nullptr;
    cache->offset_table_id = mask_id;
    *buffer = (LineCacheData){.header = mask->header};
    const unsigned bits = mask->header.width_px * mask->header.height_px;
    if (!freeink__face(face)->color && bits <= 8 * CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE) {
      memcpy(g->data, mask->data, CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE);
      buffer->is_bitmap_loaded = true;
    }
    g = mask;
  }
  cache->glyph_buffer_key = key;
  if (cached)
    memcpy(cached, buffer, sizeof(LineCacheItem));
  else
    keyed_circular_cache_push(&cache->line_cache, key, buffer);
  return g;
}

static int prv_slot(uint32_t id) {
  switch (id) {
#define FI_SYSTEM_FACE(name, slot) \
  case RESOURCE_ID_##name:         \
    return slot;
#include "FreeInkSlots.inc"
#undef FI_SYSTEM_FACE
    default:
      return -1;
  }
}

bool freeink__owns(const FontResource *res) {
  return res->md.hash_table_size == 0 && FONT_VERSION(res->md.version) == FONT_VERSION_3 &&
         res->app_num == graphics_resource_get_system_store() && prv_slot(res->resource_id) >= 0;
}

bool freeink__init(FontResource *base) {
  const FreeInkFace *face = freeink__face(prv_slot(base->resource_id));
  if (!face || base->app_num != graphics_resource_get_system_store())
    return false;
  // Normal v3 resources always have a hash table. System projections do not.
  base->md = (FontMetaData){
    .version = FONT_VERSION_3 | (face->color ? VERSION_FIELD_FEATURE_COLOR : 0),
    .max_height = face->size,
    .number_of_glyphs = face->characters,
    .wildcard_codepoint = face->wildcard,
    .codepoint_bytes = 4,
  };
  return true;
}

bool freeink__read(unsigned offset, void *out, size_t length) {
  static bool ready;
  uint32_t store = graphics_resource_get_system_store();
  if (!ready) {
    if (!graphics_resource_prepare(store, RESOURCE_ID_FREEINK_SYSTEM))
      return false;
    ready = true;
  }
  return graphics_resource_read(store, RESOURCE_ID_FREEINK_SYSTEM, offset, out, length) == length;
}

Codepoint freeink__compose(const FontResource *base, Codepoint cp, Codepoint mark) {
  if (!freeink__owns(base))
    return cp;
  uint32_t pair = freeink__pair(cp, mark);
  if (cp == pair)
    return cp;
  return freeink__advance(prv_slot(base->resource_id), pair) >= 0 ? pair : cp;
}

const GlyphData *freeink__get_glyph(FontCache *cache, const FontResource *base, Codepoint cp,
                                    bool bitmap) {
  int slot = prv_slot(base->resource_id);
  if (slot < 0 || cp > 0x10ffff || base->app_num != graphics_resource_get_system_store())
    return nullptr;
  return prv_resolve(cache, slot, cp, bitmap);
}
