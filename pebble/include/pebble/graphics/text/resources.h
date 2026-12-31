/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/compiler.h>
#include <pbl/util/keyed_circular_cache.h>

#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/fonts/codepoint.h>
#include <pebble/graphics/fonts/private.h>

typedef struct PBL_PACKED {
  uint8_t width_px;
  union {
    uint8_t height_px;
    uint8_t num_rle_units;
  };
  int8_t left_offset_px;
  int8_t top_offset_px;
  int8_t horiz_advance;
} GlyphHeaderData;

typedef struct PBL_PACKED {
  uint8_t width_px;
  uint8_t height_px;
  int8_t left_offset_px;
  int8_t top_offset_px;
  uint8_t empty[3];
  int8_t horiz_advance;
} GlyphHeaderDataV1;

typedef struct PBL_PACKED {
  GlyphHeaderData header;
  uint32_t data[];
} GlyphData;

//! Body that follows GlyphHeaderData in fonts with FEATURE_COLOR, then
//! palette[palette_size] (GColor8) and data[data_len]
typedef struct PBL_PACKED {
  uint8_t encoding;
  uint8_t palette_size;
  uint16_t data_len;
} ColorGlyphHeader;

#define COLOR_GLYPH_BPP(_encoding)  (1 << ((_encoding) & 0x3))
#define COLOR_GLYPH_MODE(_encoding) (((_encoding) >> 2) & 0x3)
#define COLOR_GLYPH_MAX_PALETTE     16

typedef enum {
  ColorGlyphModeRaw = 0,
  ColorGlyphModeRle = 1,
  ColorGlyphModeTinted = 2,
} ColorGlyphMode;

//! Maps a codepoint to the location of the actual font data.
typedef struct PBL_PACKED {
  Codepoint codepoint : 16;
  uint16_t offset;
} OffsetTableEntry_2_2;

typedef struct PBL_PACKED {
  Codepoint codepoint : 16;
  uint32_t offset;
} OffsetTableEntry_2_4;

typedef struct PBL_PACKED {
  Codepoint codepoint;
  uint32_t offset;
} OffsetTableEntry_4_4;

typedef struct PBL_PACKED {
  Codepoint codepoint;
  uint16_t offset;
} OffsetTableEntry_4_2;

// Slightly bigger than the biggest glyph we have
// This is the size in bytes for the glyph bitmap data.
#define CACHE_GLYPH_SIZE CONFIG_GRAPHICS_TEXT_MAX_GLYPH_SIZE

typedef struct {
  uint32_t resource_offset;
  //! Whether the bitmap data in this structure is valid.
  bool is_bitmap_loaded;

  //! GlyphData header; its bitmap follows it when is_bitmap_loaded
  GlyphHeaderData header;
} LineCacheData;

#define LINE_CACHE_SIZE CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_SIZE

//! A LineCacheData, and the bitmap of a glyph small enough
typedef struct {
  uint8_t data[sizeof(LineCacheData) + CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE] PBL_ALIGNED(4);
} LineCacheItem;

// Allow 1K max for offset tables
#define OFFSET_TABLE_MAX_SIZE (1024)

typedef struct FontCache {
  int offset_table_id;
  uint16_t offset_table_size;
  //! The currently loaded font's offset table.
  //! @note this needs to be able to accommodate legacy fonts
  union {
    OffsetTableEntry_2_2 offsets_buffer_2_2[OFFSET_TABLE_MAX_SIZE / sizeof(OffsetTableEntry_2_2)];
    OffsetTableEntry_2_4 offsets_buffer_2_4[OFFSET_TABLE_MAX_SIZE / sizeof(OffsetTableEntry_2_4)];
    OffsetTableEntry_4_2 offsets_buffer_4_2[OFFSET_TABLE_MAX_SIZE / sizeof(OffsetTableEntry_4_2)];
    OffsetTableEntry_4_4 offsets_buffer_4_4[OFFSET_TABLE_MAX_SIZE / sizeof(OffsetTableEntry_4_4)];
    // A generated glyph does not need a font offset table. Invalidate offset_table_id before use.
    uint8_t wide_glyph[OFFSET_TABLE_MAX_SIZE];
  };
  //! line_cache's backing storage for keys
  KeyedCircularCacheKey cache_keys[LINE_CACHE_SIZE];
  //! line_cache's backing storage for data
  LineCacheItem cache_data[LINE_CACHE_SIZE];
  //! some scratch space so we don't need to create a LineCacheData on the stack, with room for the
  //! bitmap as line_cache copies whole items
  union {
    LineCacheData cache_data_scratch;
    LineCacheItem cache_item_scratch;
  };

  //! cache_key for the last used glyph
  uint32_t glyph_buffer_key;
  //! data for the last used glyph
  uint8_t glyph_buffer[sizeof(LineCacheData) + CACHE_GLYPH_SIZE];
  KeyedCircularCache line_cache;
  const FontResource *cached_font;
  //! g_font_language_generation the cache was filled under
  uint32_t language_generation;
  //! System font that language_fonts extend, and the slots already fetched for it
  uint32_t language_base_id;
  uint8_t language_fetched;
  //! Other packs' fonts, one per slot so pointers into them stay valid while the base is unchanged
  FontInfo language_fonts[CONFIG_GRAPHICS_TEXT_EXTRA_FONTS];
} FontCache;

typedef struct {
  //! Pixels to add to the glyph's top_offset when drawing, non-zero only when another font
  //! (emoji or system fallback) supplied the glyph
  int16_t baseline_adjust;
  //! Font resource the glyph was read from
  const FontResource *font_res;
  //! Offset of the glyph header within font_res
  uint32_t offset;
} GlyphLocation;

//! @param font_cache The font cache to look up the glyph in
//! @param codepoint The codepoint to get the glyph for
//! @param font_info The font to get the glyph from
//! @param location_out optional: where the glyph was found
//! @note for color glyphs only the header is returned; the body is streamed from location_out
const GlyphData *text_resources_get_glyph(FontCache *font_cache, Codepoint codepoint,
                                          FontInfo *font_info, GlyphLocation *location_out);

//! @return Where a glyph draws relative to the start of its line of text. A codepoint the font
//! lacks gives the frame of the glyph drawn in its place (from the fallback font, the wildcard
//! box or a space), as text_resources_get_glyph() does; GRectZero only if none of those load.
GRect text_resources_get_glyph_frame(FontCache *font_cache, Codepoint codepoint,
                                     FontInfo *font_info);

bool text_resources_glyph_is_color(const GlyphLocation *location);

//! Empties the font cache, e.g. on context init or after the language packs changed
void text_resources_reset_cache(FontCache *font_cache);

int8_t text_resources_get_glyph_horiz_advance(FontCache *font_cache, Codepoint codepoint,
                                              FontInfo *font_info);

//! @return Whether the font, its language packs or the fallback font draw this codepoint, rather
//! than a substitute such as the wildcard box
bool text_resources_has_glyph(FontCache *font_cache, Codepoint codepoint, FontInfo *font_info);

//! Initialize a FontInfo struct with resource contents
//! A FontInfo contains references to up to *two* font resources: a "base" font and an "extension".
//! The base font is part of the system resources pack and contains latin characters and emoji
//! The extension font contains additional characters required to display localized UI or
//! notifications.
//! @note the extension may not be installed and may be removed at any give time
//! @param app_num the resource store of this font, as the system's or an app's
//! @param font_resource the "base" resource id
//! @param extension_resource the "extension" resource id
//! @param font_info a pointer to the fontinfo struct to initialize
bool text_resources_init_font(uint32_t app_num, uint32_t font_resource, uint32_t extension_resource,
                              FontInfo *font_info);
