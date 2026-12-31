/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#include "freeink_system.h"

#include <string.h>

#include <pbl_test.h>
#include <pebble/graphics/text/resources.h>
#include <pebble/resource/resource.h>
#include <resource/resource_ids.auto.h>

extern FontInfo *s_test_fallback_font;

static FontCache s_cache;
static FontInfo s_primary;
static FontInfo s_resident;
static unsigned s_decodes;
static bool s_unreadable;

const FreeInkFace *freeink__face(unsigned slot) {
  static const FreeInkFace faces[] = {
    {.size = 14, .wildcard = '?'},
    {.size = 18, .wildcard = '?'},
  };
  return slot < 2 ? &faces[slot] : nullptr;
}

uint32_t freeink__pair(uint32_t base, uint32_t mark) {
  return base;
}

int freeink__advance(unsigned slot, uint32_t cp) {
  if (cp == '?' || cp == ' ')
    return 6;
  return slot == 1 && cp == 'W' ? 48 : -1;
}

bool freeink__decode(unsigned slot, uint32_t cp, FreeInkMetrics *metrics, uint8_t *out,
                     size_t size) {
  ++s_decodes;
  int advance = freeink__advance(slot, cp);
  if (advance < 0 || (slot && s_unreadable))
    return false;
  *metrics = (FreeInkMetrics){.width = advance, .height = cp == 'W' ? 48 : 8, .advance = advance};
  size_t bytes = ((metrics->width * metrics->height + 31) / 32) * 4;
  if (bytes > size)
    return false;
  memset(out, 0x45, bytes);
  return true;
}

PBL_TEST_SETUP(freeink_text) {
  s_unreadable = false;
  s_decodes = 0;
  text_resources_reset_cache(&s_cache);
  pbl_test_assert(text_resources_init_font(SYSTEM_APP, RESOURCE_ID_GOTHIC_18, 0, &s_primary));
  pbl_test_assert(
      text_resources_init_font(SYSTEM_APP, RESOURCE_ID_FONT_FALLBACK_INTERNAL, 0, &s_resident));
  s_test_fallback_font = &s_resident;
}

PBL_TEST(freeink_text, measure_and_preload_wide_mask) {
  pbl_test_assert_eq(text_resources_get_glyph_horiz_advance(&s_cache, 'W', &s_primary), 48);
  pbl_test_assert_eq(s_decodes, 0);
  for (int i = 0; i < 2; i++) {
    const GlyphData *g = text_resources_get_glyph(&s_cache, 'W', &s_primary, nullptr);
    pbl_test_assert(g);
    pbl_test_assert_eq(g->header.width_px, 48);
    pbl_test_assert_eq(((const uint8_t *)g->data)[287], 0x45);
  }
  pbl_test_assert_eq(s_decodes, 1);
  // Loading a native font's offset table reuses the mask storage.
  s_cache.offset_table_id = 0;
  pbl_test_assert(text_resources_get_glyph(&s_cache, 'W', &s_primary, nullptr));
  pbl_test_assert_eq(s_decodes, 2);
}

PBL_TEST(freeink_text, unreadable_resource_uses_resident_wildcard) {
  s_unreadable = true;
  GlyphLocation where;
  const GlyphData *g = text_resources_get_glyph(&s_cache, 'W', &s_primary, &where);
  pbl_test_assert(g);
  pbl_test_assert(where.font_res == &s_resident.base);
  pbl_test_assert_eq(g->header.horiz_advance, 6);
  pbl_test_assert_eq(where.baseline_adjust, 4);
  s_unreadable = false;
  g = text_resources_get_glyph(&s_cache, 'W', &s_primary, &where);
  pbl_test_assert(g);
  pbl_test_assert_eq(g->header.horiz_advance, 48);
  pbl_test_assert(where.font_res == &s_primary.base);
}
