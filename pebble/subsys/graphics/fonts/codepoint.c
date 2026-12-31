/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>

#include <pbl/util/size.h>

#include <pebble/graphics/fonts/codepoint.h>

#define MAX_LATIN_CODEPOINT              0x02AF
#define MIN_UNIFIED_EMOJI_CODEPOINT      0x1F300
#define MAX_UNIFIED_EMOJI_CODEPOINT      0x1FAFF
#define MIN_MISC_TECHNICAL_CODEPOINT     0x2300
#define MAX_MISC_TECHNICAL_CODEPOINT     0x23FF
#define MIN_MISC_SYMBOLS_CODEPOINT       0x2600
#define MAX_MISC_SYMBOLS_CODEPOINT       0x27BF
#define MIN_MISC_ARROWS_CODEPOINT        0x2B00
#define MAX_MISC_ARROWS_CODEPOINT        0x2BFF
#define MIN_ENCLOSED_EMOJI_CODEPOINT     0x1F100
#define MAX_ENCLOSED_EMOJI_CODEPOINT     0x1F2FF
#define MIN_REGIONAL_INDICATOR_CODEPOINT 0x1F1E6
#define MAX_REGIONAL_INDICATOR_CODEPOINT 0x1F1FF
#define MIN_SYMBOLS_CODEPOINT            0x2000
#define MAX_SYMBOLS_CODEPOINT            0x2BFF
#define MIN_IDEOGRAPH_CODEPOINT          0x2e80
#define MIN_SPECIAL_CODEPOINT            0xE0A0
#define MAX_SPECIAL_CODEPOINT            0xE0A2
#define MIN_SKIN_TONE_CODEPOINT          0x1F3FB
#define MAX_SKIN_TONE_CODEPOINT          0x1F3FF

// Note: Please keep these sorted. These are emoji-presentation codepoints outside the
// ranges checked in codepoint_is_emoji(). Geometric Shapes (25xx) are listed one by one
// because that block also holds glyphs the base fonts carry (the lozenge 25CA and the
// wildcard box 25AF), which must keep resolving to the base font.
static const Codepoint NONSTANDARD_EMOJI_CODEPOINTS[] = {
  0x2192, // rightwards_arrow
  0x25AA, // black_small_square
  0x25AB, // white_small_square
  0x25B6, // black_right_pointing_triangle
  0x25BA, // black_right_pointing_pointer
  0x25C0, // black_left_pointing_triangle
  0x25FB, // white_medium_square
  0x25FC, // black_medium_square
  0x25FD, // white_medium_small_square
  0x25FE, // black_medium_small_square
};

// Note: Please keep these sorted
// Unicode TR14 line break classes: spaces with class BA (Break After) allow line breaks.
// Non-breaking spaces (class GL): U+00A0, U+2007, U+202F are intentionally excluded.
static const Codepoint END_OF_WORD_CODEPOINTS[] = {
  NULL_CODEPOINT,                      // 0x0
  NEWLINE_CODEPOINT,                   // 0xa
  SPACE_CODEPOINT,                     // 0x20
  HYPHEN_CODEPOINT,                    // 0x2d
  EN_QUAD_CODEPOINT,                   // 0x2000 (BA)
  EM_QUAD_CODEPOINT,                   // 0x2001 (BA)
  EN_SPACE_CODEPOINT,                  // 0x2002 (BA)
  EM_SPACE_CODEPOINT,                  // 0x2003 (BA)
  THREE_PER_EM_SPACE_CODEPOINT,        // 0x2004 (BA)
  FOUR_PER_EM_SPACE_CODEPOINT,         // 0x2005 (BA)
  SIX_PER_EM_SPACE_CODEPOINT,          // 0x2006 (BA)
  PUNCTUATION_SPACE_CODEPOINT,         // 0x2008 (BA)
  THIN_SPACE_CODEPOINT,                // 0x2009 (BA)
  HAIR_SPACE_CODEPOINT,                // 0x200a (BA)
  ZERO_WIDTH_SPACE_CODEPOINT,          // 0x200b
  MEDIUM_MATHEMATICAL_SPACE_CODEPOINT, // 0x205f (BA)
  IDEOGRAPHIC_SPACE_CODEPOINT,         // 0x3000 (BA)
};

//  Note: Please keep these sorted
static const Codepoint FORMATTING_CODEPOINTS[] = {
  0x7F,   // delete
  0x200C, // zero-width non-joiner
  0x200D, // zero-width joiner
  0x200E, // left to right
  0x200F, // right to left
  0x202A, // bidirectional - right to left
  0x202B, // bidirectional - right to left embedding
  0x202C, // bidirectional - pop direction
  0x202D, // left to right override
  0x202E, // right to left override
  0x20E3, // combining enclosing keycap; no font has the ring, keep the base digit
  0xFE0E, // variation selector 1
  0xFE0F, // variation selector 2
  0xFEFF, // zero-width-no-break
  0xFFFC, // object replacement character
};

// Note: Please keep these sorted
static const Codepoint ZERO_WIDTH_CODEPOINTS[] = {
  ZERO_WIDTH_SPACE_CODEPOINT,
  WORD_JOINER_CODEPOINT,
};

static bool codepoint_in_list(const Codepoint codepoint, const Codepoint *codepoints, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    if (codepoints[i] >= codepoint) {
      return (codepoints[i] == codepoint);
    }
  }

  return false;
}

bool codepoint_is_unicode_space(const Codepoint codepoint) {
  switch (codepoint) {
    case NO_BREAK_SPACE_CODEPOINT:
    case EN_QUAD_CODEPOINT:
    case EM_QUAD_CODEPOINT:
    case EN_SPACE_CODEPOINT:
    case EM_SPACE_CODEPOINT:
    case THREE_PER_EM_SPACE_CODEPOINT:
    case FOUR_PER_EM_SPACE_CODEPOINT:
    case SIX_PER_EM_SPACE_CODEPOINT:
    case FIGURE_SPACE_CODEPOINT:
    case PUNCTUATION_SPACE_CODEPOINT:
    case THIN_SPACE_CODEPOINT:
    case HAIR_SPACE_CODEPOINT:
    case NARROW_NO_BREAK_SPACE_CODEPOINT:
    case MEDIUM_MATHEMATICAL_SPACE_CODEPOINT:
    case IDEOGRAPHIC_SPACE_CODEPOINT:
      return true;
    default:
      return false;
  }
}

bool codepoint_is_formatting_indicator(const Codepoint codepoint) {
#ifdef PEBBLE_FREEINK
  // A variation selector has no separate glyph or advance.
  if ((codepoint >= 0xfe00 && codepoint <= 0xfe0f) ||
      (codepoint >= 0xe0100 && codepoint <= 0xe01ef))
    return true;
#endif
  return codepoint_in_list(codepoint, FORMATTING_CODEPOINTS, PBL_ARRAY_SIZE(FORMATTING_CODEPOINTS));
}

bool codepoint_is_ideograph(const Codepoint codepoint) {
  if (codepoint > MIN_IDEOGRAPH_CODEPOINT) {
    // non ideographic characters. This is an approximation that is good enough until
    // we start supporting some exotic scripts (e.g. tibetan)
    return true;
  } else {
    return false;
  }
}

// see http://www.unicode.org/reports/tr14/ for the whole enchilada
bool codepoint_is_end_of_word(const Codepoint codepoint) {
  return codepoint_in_list(codepoint, END_OF_WORD_CODEPOINTS,
                           PBL_ARRAY_SIZE(END_OF_WORD_CODEPOINTS));
}

// see http://unicode.org/reports/tr51/ section 2.2 "Diversity"
bool codepoint_is_skin_tone_modifier(const Codepoint codepoint) {
  return (codepoint >= MIN_SKIN_TONE_CODEPOINT && codepoint <= MAX_SKIN_TONE_CODEPOINT);
}

bool codepoint_should_skip(const Codepoint codepoint) {
  return ((codepoint < 0x20 && codepoint != NEWLINE_CODEPOINT) ||
          (codepoint >= 0x80 && codepoint <= 0x9F) ||
          (codepoint >= 0x2061 && codepoint <= 0x206F) ||
          (codepoint >= 0xFFF9 && codepoint <= 0xFFFB) ||
          (codepoint >= 0xE0000 && codepoint <= 0xE007F) ||
          (codepoint >= 0x100000 && codepoint <= 0x10FFFD) ||
          (codepoint_is_skin_tone_modifier(codepoint)));
}

bool codepoint_is_zero_width(const Codepoint codepoint) {
  return codepoint_in_list(codepoint, ZERO_WIDTH_CODEPOINTS, PBL_ARRAY_SIZE(ZERO_WIDTH_CODEPOINTS));
}

bool codepoint_is_latin(const Codepoint codepoint) {
  return (codepoint <= MAX_LATIN_CODEPOINT ||
          (codepoint >= MIN_SYMBOLS_CODEPOINT && codepoint <= MAX_SYMBOLS_CODEPOINT));
}

bool codepoint_is_emoji(const Codepoint codepoint) {
  // search for the codepoint in the list of nonstandard emoji codepoints first.
  const bool found = codepoint_in_list(codepoint, NONSTANDARD_EMOJI_CODEPOINTS,
                                       PBL_ARRAY_SIZE(NONSTANDARD_EMOJI_CODEPOINTS));
  if (found) {
    return true;
  }
  return (codepoint >= MIN_UNIFIED_EMOJI_CODEPOINT && codepoint <= MAX_UNIFIED_EMOJI_CODEPOINT) ||
         (codepoint >= MIN_MISC_TECHNICAL_CODEPOINT && codepoint <= MAX_MISC_TECHNICAL_CODEPOINT) ||
         (codepoint >= MIN_MISC_SYMBOLS_CODEPOINT && codepoint <= MAX_MISC_SYMBOLS_CODEPOINT) ||
         (codepoint >= MIN_MISC_ARROWS_CODEPOINT && codepoint <= MAX_MISC_ARROWS_CODEPOINT) ||
         (codepoint >= MIN_ENCLOSED_EMOJI_CODEPOINT && codepoint <= MAX_ENCLOSED_EMOJI_CODEPOINT);
}

bool codepoint_is_regional_indicator(const Codepoint codepoint) {
  return (codepoint >= MIN_REGIONAL_INDICATOR_CODEPOINT &&
          codepoint <= MAX_REGIONAL_INDICATOR_CODEPOINT);
}

Codepoint emoji_shape_pair(const Codepoint curr_cp, const Codepoint next_cp, bool *consumed_next) {
  *consumed_next = false;

  // A flag is a pair of regional indicators; the emoji font carries no
  // per-country glyphs, so both draw as one generic flag.
  if (codepoint_is_regional_indicator(curr_cp)) {
    *consumed_next = codepoint_is_regional_indicator(next_cp);
    return FLAG_CODEPOINT;
  }

  return curr_cp;
}

// A Hebrew letter and one point, and the precomposed letter they make: the
// canonical decompositions of the Alphabetic Presentation Forms, by base then point.
typedef struct {
  uint16_t base;
  uint16_t point;
  uint16_t composed;
} HebrewComposition;

static const HebrewComposition HEBREW_COMPOSITIONS[] = {
  {0x05D0, 0x05B7, 0xFB2E}, // Letter Alef With Patah
  {0x05D0, 0x05B8, 0xFB2F}, // Letter Alef With Qamats
  {0x05D0, 0x05BC, 0xFB30}, // Letter Alef With Mapiq
  {0x05D1, 0x05BC, 0xFB31}, // Letter Bet With Dagesh
  {0x05D1, 0x05BF, 0xFB4C}, // Letter Bet With Rafe
  {0x05D2, 0x05BC, 0xFB32}, // Letter Gimel With Dagesh
  {0x05D3, 0x05BC, 0xFB33}, // Letter Dalet With Dagesh
  {0x05D4, 0x05BC, 0xFB34}, // Letter He With Mapiq
  {0x05D5, 0x05B9, 0xFB4B}, // Letter Vav With Holam
  {0x05D5, 0x05BC, 0xFB35}, // Letter Vav With Dagesh
  {0x05D6, 0x05BC, 0xFB36}, // Letter Zayin With Dagesh
  {0x05D8, 0x05BC, 0xFB38}, // Letter Tet With Dagesh
  {0x05D9, 0x05B4, 0xFB1D}, // Letter Yod With Hiriq
  {0x05D9, 0x05BC, 0xFB39}, // Letter Yod With Dagesh
  {0x05DA, 0x05BC, 0xFB3A}, // Letter Final Kaf With Dagesh
  {0x05DB, 0x05BC, 0xFB3B}, // Letter Kaf With Dagesh
  {0x05DB, 0x05BF, 0xFB4D}, // Letter Kaf With Rafe
  {0x05DC, 0x05BC, 0xFB3C}, // Letter Lamed With Dagesh
  {0x05DE, 0x05BC, 0xFB3E}, // Letter Mem With Dagesh
  {0x05E0, 0x05BC, 0xFB40}, // Letter Nun With Dagesh
  {0x05E1, 0x05BC, 0xFB41}, // Letter Samekh With Dagesh
  {0x05E3, 0x05BC, 0xFB43}, // Letter Final Pe With Dagesh
  {0x05E4, 0x05BC, 0xFB44}, // Letter Pe With Dagesh
  {0x05E4, 0x05BF, 0xFB4E}, // Letter Pe With Rafe
  {0x05E6, 0x05BC, 0xFB46}, // Letter Tsadi With Dagesh
  {0x05E7, 0x05BC, 0xFB47}, // Letter Qof With Dagesh
  {0x05E8, 0x05BC, 0xFB48}, // Letter Resh With Dagesh
  {0x05E9, 0x05BC, 0xFB49}, // Letter Shin With Dagesh
  {0x05E9, 0x05C1, 0xFB2A}, // Letter Shin With Shin Dot
  {0x05E9, 0x05C2, 0xFB2B}, // Letter Shin With Sin Dot
  {0x05EA, 0x05BC, 0xFB4A}, // Letter Tav With Dagesh
  {0x05F2, 0x05B7, 0xFB1F}, // Ligature Yiddish Yod Yod Patah
  {0xFB49, 0x05C1, 0xFB2C}, // Letter Shin With Dagesh And Shin Dot
  {0xFB49, 0x05C2, 0xFB2D}, // Letter Shin With Dagesh And Sin Dot
};

Codepoint hebrew_compose_pair(const Codepoint curr_cp, const Codepoint next_cp,
                              bool *consumed_next) {
  *consumed_next = false;

  if (next_cp < 0x05B0 || next_cp > 0x05C7) {
    return curr_cp;
  }
  for (size_t i = 0; i < PBL_ARRAY_SIZE(HEBREW_COMPOSITIONS); i++) {
    const HebrewComposition *c = &HEBREW_COMPOSITIONS[i];
    if (c->base == curr_cp && c->point == next_cp) {
      *consumed_next = true;
      return c->composed;
    }
  }
  return curr_cp;
}

bool codepoint_is_special(const Codepoint codepoint) {
  return (codepoint >= MIN_SPECIAL_CODEPOINT && codepoint <= MAX_SPECIAL_CODEPOINT);
}
