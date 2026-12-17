/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/graphics/fonts/codepoint.h>

///////////////////////////////////////////////////////////
// Stubs

///////////////////////////////////////////////////////////
// Tests

PBL_TEST_SETUP(codepoint) {
}

PBL_TEST_TEARDOWN(codepoint) {
}

PBL_TEST(codepoint, is_unicode_space) {
  // All Unicode space variants should be recognized
  pbl_test_assert(codepoint_is_unicode_space(NO_BREAK_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(EN_QUAD_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(EM_QUAD_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(EN_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(THREE_PER_EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(FOUR_PER_EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(SIX_PER_EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(FIGURE_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(PUNCTUATION_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(THIN_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(HAIR_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(NARROW_NO_BREAK_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(MEDIUM_MATHEMATICAL_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_unicode_space(IDEOGRAPHIC_SPACE_CODEPOINT));

  // Regular space and other characters should not match
  pbl_test_assert(!codepoint_is_unicode_space(SPACE_CODEPOINT));
  pbl_test_assert(!codepoint_is_unicode_space('A'));
  pbl_test_assert(!codepoint_is_unicode_space(ZERO_WIDTH_SPACE_CODEPOINT));
  pbl_test_assert(!codepoint_is_unicode_space(NEWLINE_CODEPOINT));
  pbl_test_assert(!codepoint_is_unicode_space(ELLIPSIS_CODEPOINT));
}

PBL_TEST(codepoint, end_of_word_breakable_spaces) {
  // Unicode spaces with TR14 class BA (Break After) should be word breaks
  pbl_test_assert(codepoint_is_end_of_word(EN_QUAD_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(EM_QUAD_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(EN_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(THREE_PER_EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(FOUR_PER_EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(SIX_PER_EM_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(PUNCTUATION_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(THIN_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(HAIR_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(MEDIUM_MATHEMATICAL_SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(IDEOGRAPHIC_SPACE_CODEPOINT));
}

PBL_TEST(codepoint, end_of_word_non_breaking_spaces) {
  // Non-breaking spaces (TR14 class GL) must NOT be word breaks
  pbl_test_assert(!codepoint_is_end_of_word(NO_BREAK_SPACE_CODEPOINT));
  pbl_test_assert(!codepoint_is_end_of_word(FIGURE_SPACE_CODEPOINT));
  pbl_test_assert(!codepoint_is_end_of_word(NARROW_NO_BREAK_SPACE_CODEPOINT));
}

PBL_TEST(codepoint, end_of_word_existing) {
  // Existing word break characters should still work
  pbl_test_assert(codepoint_is_end_of_word(NULL_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(NEWLINE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(SPACE_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(HYPHEN_CODEPOINT));
  pbl_test_assert(codepoint_is_end_of_word(ZERO_WIDTH_SPACE_CODEPOINT));

  // Regular characters should not be word breaks
  pbl_test_assert(!codepoint_is_end_of_word('A'));
  pbl_test_assert(!codepoint_is_end_of_word('0'));
}

PBL_TEST(codepoint, should_skip_controls) {
  // C0 controls (except newline) should be skipped
  pbl_test_assert(codepoint_should_skip(NULL_CODEPOINT));
  pbl_test_assert(codepoint_should_skip(0x01));
  pbl_test_assert(codepoint_should_skip(0x07)); // bell
  pbl_test_assert(codepoint_should_skip(0x09)); // tab
  pbl_test_assert(codepoint_should_skip(0x0D)); // carriage return
  pbl_test_assert(codepoint_should_skip(0x1F));

  // Newline must NOT be skipped (it's a line break)
  pbl_test_assert(!codepoint_should_skip(NEWLINE_CODEPOINT));

  // C1 controls (U+0080-U+009F) should be skipped — they have no visible glyphs
  // and otherwise render as the font's wildcard box.
  pbl_test_assert(codepoint_should_skip(0x80));
  pbl_test_assert(codepoint_should_skip(0x85)); // NEL
  pbl_test_assert(codepoint_should_skip(0x9F));

  // Word-Joiner block (U+2061-U+206F): invisible math operators, BiDi isolates,
  // deprecated formatting — none have visible glyphs in our fonts.
  // U+2060 WORD JOINER is excluded — it is needed for CJK word segmentation.
  pbl_test_assert(!codepoint_should_skip(0x2060)); // word joiner — handled separately
  pbl_test_assert(codepoint_should_skip(0x2062));  // invisible times
  pbl_test_assert(codepoint_should_skip(0x2066));  // LRI
  pbl_test_assert(codepoint_should_skip(0x2069));  // PDI
  pbl_test_assert(codepoint_should_skip(0x206F));  // nominal digit shapes (deprecated)

  // Interlinear annotation anchors and tag characters
  pbl_test_assert(codepoint_should_skip(0xFFF9));  // interlinear anchor
  pbl_test_assert(codepoint_should_skip(0xFFFB));  // interlinear terminator
  pbl_test_assert(codepoint_should_skip(0xE0001)); // language tag
  pbl_test_assert(codepoint_should_skip(0xE007F)); // cancel tag

  // Supplementary Private Use Area-B (Apple SF Symbols) should be skipped
  pbl_test_assert(codepoint_should_skip(0x100000)); // start of typical SF Symbols range
  pbl_test_assert(codepoint_should_skip(0x10FFFD));

  // Supplementary Private Use Area-A is used by icon fonts (e.g. Nerd Fonts)
  pbl_test_assert(!codepoint_should_skip(0xF0000));
  pbl_test_assert(!codepoint_should_skip(0xF0084)); // nf-md-battery_charging
  pbl_test_assert(!codepoint_should_skip(0xFFFFD));

  // Boundary characters around C1 must NOT be skipped
  pbl_test_assert(!codepoint_should_skip(0x7F)); // DEL — handled by formatting indicator
  pbl_test_assert(!codepoint_should_skip(0xA0)); // no-break space — printable
  pbl_test_assert(!codepoint_should_skip(' '));
  pbl_test_assert(!codepoint_should_skip('A'));

  // Codepoints just outside the new ranges must NOT be skipped
  pbl_test_assert(!codepoint_should_skip(0x205F)); // medium math space — printable
  pbl_test_assert(!codepoint_should_skip(0x2070)); // superscript zero — printable
  pbl_test_assert(!codepoint_should_skip(0xFFF8)); // unassigned, but not in our skip range
  pbl_test_assert(
      !codepoint_should_skip(0xFFFC)); // object replacement — handled by formatting indicator
  pbl_test_assert(!codepoint_should_skip(0xEFFFF));
}

PBL_TEST(codepoint, formatting_indicator_invisibles) {
  // Object replacement character (used by iOS for inline attachments) must be
  // treated as a formatting indicator so it doesn't render as a tofu box.
  pbl_test_assert(codepoint_is_formatting_indicator(0xFFFC));
  // BiDi controls — full U+202A-U+202E block including the previously-missed
  // RLE (U+202B) and RLO (U+202E)
  pbl_test_assert(codepoint_is_formatting_indicator(0x202A));
  pbl_test_assert(codepoint_is_formatting_indicator(0x202B));
  pbl_test_assert(codepoint_is_formatting_indicator(0x202C));
  pbl_test_assert(codepoint_is_formatting_indicator(0x202D));
  pbl_test_assert(codepoint_is_formatting_indicator(0x202E));
  // Combining enclosing keycap (1️⃣ = digit + FE0F + 20E3): no font has the
  // ring, so it must vanish and leave the plain digit.
  pbl_test_assert(codepoint_is_formatting_indicator(0x20E3));
  // Existing entries still recognised
  pbl_test_assert(codepoint_is_formatting_indicator(0x7F));
  pbl_test_assert(codepoint_is_formatting_indicator(0xFEFF));
  // Unrelated codepoints are not
  pbl_test_assert(!codepoint_is_formatting_indicator('A'));
  pbl_test_assert(!codepoint_is_formatting_indicator(0xFFFD)); // replacement char
}

// A regional-indicator pair (a flag) folds into the generic flag codepoint and
// consumes the second indicator.
PBL_TEST(codepoint, flag_pair_folds) {
  bool consumed = false;
  // Regional indicators U (0x1F1FA) and S (0x1F1F8), the 🇺🇸 pair
  Codepoint cp = emoji_shape_pair(0x1F1FA, 0x1F1F8, &consumed);
  pbl_test_assert_eq(cp, FLAG_CODEPOINT);
  pbl_test_assert(consumed);
}

// A stray single indicator maps to the flag codepoint without consuming the
// codepoint after it.
PBL_TEST(codepoint, stray_indicator_maps_to_flag) {
  bool consumed = true;
  Codepoint cp = emoji_shape_pair(0x1F1E6, ' ', &consumed);
  pbl_test_assert_eq(cp, FLAG_CODEPOINT);
  pbl_test_assert(!consumed);
}

// Anything else passes through untouched.
PBL_TEST(codepoint, emoji_shape_pair_passthrough) {
  bool consumed = true;
  Codepoint cp = emoji_shape_pair('A', 0x1F1E6, &consumed);
  pbl_test_assert_eq(cp, 'A');
  pbl_test_assert(!consumed);

  cp = emoji_shape_pair(0x1F600, 0x1F1E6, &consumed); // non-indicator emoji
  pbl_test_assert_eq(cp, 0x1F600);
  pbl_test_assert(!consumed);
}

// Emoji outside the emoji blocks are listed one by one, so their neighbors stay text.
PBL_TEST(codepoint, emoji_outside_emoji_blocks) {
  const Codepoint emoji[] = {
    0x203C, 0x2049, 0x2192, 0x2194, 0x2199, 0x21A9, 0x21AA,  0x24C2,
    0x2934, 0x2935, 0x3030, 0x303D, 0x3297, 0x3299, 0x1F004, 0x1F0CF,
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(emoji); i++) {
    pbl_test_assert(codepoint_is_emoji(emoji[i]));
  }

  const Codepoint text[] = {
    0x203B, 0x2193, 0x219A, 0x21A8, 0x24C3, 0x25AF, 0x25CA, 0x2933, 0x3031, 0x1F005, 0x1F0CE,
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(text); i++) {
    pbl_test_assert(!codepoint_is_emoji(text[i]));
  }
}
