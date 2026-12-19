/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

//
// Definitions only for font loading and text rendering
//

// Initial version
#define FONT_VERSION_1 1
// 4 byte codepoints in offset table
#define FONT_VERSION_2 2
// feature bits: 2 or 4 byte offsets, RLE encoding
#define FONT_VERSION_3    3
#define FEATURE_OFFSET_16 (1 << 0)
#define FEATURE_RLE4      (1 << 1)
// glyph bodies are color glyphs, see docs/reference/formats/font.md
#define FEATURE_COLOR (1 << 2)

// HACK ALERT: Store the v3 FontMetaDataV3 feature bits in the top three bits of FontMetaData
// version field. We need this information at the lowest levels and can't extend FontMetaData
// for legacy support reasons.
#define FONT_VERSION(_version)          ((_version) & 0x1F)
#define HAS_FEATURE(_version, _feature) ((_version) & (_feature))
#define VERSION_FIELD_FEATURE_OFFSET_16 (1 << 7)
#define VERSION_FIELD_FEATURE_RLE4      (1 << 6)
#define VERSION_FIELD_FEATURE_COLOR     (1 << 5)

// There are now three versions of the FontMetaData structure: V1 (formerly known as 'legacy'), V2
// (still known as FontMetaData), and V3 (know as V3). We can't change the stack/memory usage
// until we drop support for existing applications so we can't simply use V3 as the base.
//
// The name 'FontMetaData' is retained instead of a more consistent 'FontMetaDataV2' because the
// uses of V1 and V3 are localized but 'FontMetaData' is used in many places, requiring many ugly
// changes.
typedef struct PBL_PACKED {
  uint8_t version;
  uint8_t max_height;
  uint16_t number_of_glyphs;
  uint16_t wildcard_codepoint;
  uint8_t hash_table_size;
  uint8_t codepoint_bytes;
  uint8_t size;
  uint8_t features;
} FontMetaDataV3;

typedef struct PBL_PACKED {
  uint8_t version;
  uint8_t max_height;
  uint16_t number_of_glyphs;
  uint16_t wildcard_codepoint;
  uint8_t hash_table_size;
  uint8_t codepoint_bytes;
} FontMetaData;

typedef struct PBL_PACKED {
  uint8_t version;
  uint8_t max_height;
  uint16_t number_of_glyphs;
  uint16_t wildcard_codepoint;
} FontMetaDataV1;

typedef struct {
  FontMetaData md;
  uint32_t app_num;
  uint32_t resource_id;
} FontResource;

typedef struct FontInfo {
  bool loaded;
  bool extended;
  uint8_t max_height;
  FontResource base;
  FontResource extension;
  //! What the application watches the extension for changes with
  void *extension_changed_cb;
} FontInfo;

typedef struct PBL_PACKED {
  uint8_t hash;
  uint8_t count;
  uint16_t offset;
} FontHashTableEntry;
