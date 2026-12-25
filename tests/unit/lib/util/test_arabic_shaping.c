/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/arabic_shaping.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>

///////////////////////////////////////////////////////////
// Stubs

///////////////////////////////////////////////////////////
// Helpers

// Shape `in`, decode the result into `cps`, return the codepoint count.
static size_t prv_shape(const char *in, uint32_t *cps, size_t max) {
  uint8_t out[128];
  size_t len = pbl_arabic_shape_text((const uint8_t *)in, strlen(in), out, sizeof(out) - 1);
  out[len] = '\0';
  size_t count = 0;
  uint8_t *ptr = out;
  while (*ptr != '\0' && count < max) {
    uint8_t *next = nullptr;
    uint32_t cp = pbl_utf8_peek_codepoint(ptr, &next);
    if (cp == 0 || next == nullptr) {
      break;
    }
    cps[count++] = cp;
    ptr = next;
  }
  return count;
}

PBL_TEST_SETUP(arabic_shaping) {
}
PBL_TEST_TEARDOWN(arabic_shaping) {
}

///////////////////////////////////////////////////////////
// Tests

// "لا" = Lam (U+0644) + Alef (U+0627) -> isolated Lam-Alef ligature U+FEFB.
PBL_TEST(arabic_shaping, lam_alef_isolated) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD9\x84\xD8\xA7", cps, 8);
  pbl_test_assert_eq(n, 1);
  pbl_test_assert_eq(cps[0], 0xFEFB);
}

// "بلا" = Beh + Lam + Alef. Beh joins forward, so the ligature takes its
// final form U+FEFC, preceded by Beh in initial form U+FE91.
PBL_TEST(arabic_shaping, lam_alef_final_after_connector) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD8\xA8\xD9\x84\xD8\xA7", cps, 8);
  pbl_test_assert_eq(n, 2);
  pbl_test_assert_eq(cps[0], 0xFE91); // Beh initial
  pbl_test_assert_eq(cps[1], 0xFEFC); // Lam-Alef final ligature
}

// "سلام" = Seen Lam Alef Meem -> Seen initial, Lam-Alef final ligature, Meem
// isolated (Alef does not join forward). Four input letters, three glyphs.
PBL_TEST(arabic_shaping, salaam_has_ligature) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", cps, 8);
  pbl_test_assert_eq(n, 3);
  pbl_test_assert_eq(cps[0], 0xFEB3); // Seen initial
  pbl_test_assert_eq(cps[1], 0xFEFC); // Lam-Alef final
  pbl_test_assert_eq(cps[2], 0xFEE1); // Meem isolated
}

// "مكمّلات" = Meem Kaf Meem shadda Lam Alef Teh. The shadda is transparent for
// joining, so the Meem stays medial and the Lam-Alef keeps its final form
// U+FEFC, not isolated U+FEFB.
PBL_TEST(arabic_shaping, diacritic_transparent_join) {
  uint32_t cps[12];
  size_t n = prv_shape("\xD9\x85\xD9\x83\xD9\x85\xD9\x91\xD9\x84\xD8\xA7\xD8\xAA", cps, 12);
  pbl_test_assert_eq(n, 6);           // seven letters, Lam-Alef ligates into one
  pbl_test_assert_eq(cps[2], 0xFEE4); // Meem medial (joins forward through the shadda)
  pbl_test_assert_eq(cps[3], 0x0651); // shadda preserved, in place
  pbl_test_assert_eq(cps[4], 0xFEFC); // Lam-Alef final (connected), not isolated FEFB
}

// Alef with Hamza above (U+0623) maps to its own ligature pair (U+FEF7/FEF8).
PBL_TEST(arabic_shaping, lam_alef_hamza_variant) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD9\x84\xD8\xA3", cps, 8); // Lam + Alef-Hamza-above
  pbl_test_assert_eq(n, 1);
  pbl_test_assert_eq(cps[0], 0xFEF7);
}

// Non-Arabic text passes through untouched.
PBL_TEST(arabic_shaping, ascii_passthrough) {
  uint32_t cps[8];
  size_t n = prv_shape("Hi", cps, 8);
  pbl_test_assert_eq(n, 2);
  pbl_test_assert_eq(cps[0], 'H');
  pbl_test_assert_eq(cps[1], 'i');
}

// pbl_arabic_shape_pair: Lam + Alef returns the ligature and flags the Alef
// consumed; anything else behaves like pbl_arabic_shape_codepoint with no consume.
PBL_TEST(arabic_shaping, base_codepoint) {
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0xFE8F), 0x0628); // Beh isolated
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0xFE90), 0x0628); // Beh final
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0xFE91), 0x0628); // Beh initial
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0xFE92), 0x0628); // Beh medial
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0xFEAE), 0x0631); // Reh final
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0xFEFB), 0xFEFB); // Lam-Alef ligature
  pbl_test_assert_eq(pbl_arabic_base_codepoint(0x0628), 0x0628);
  pbl_test_assert_eq(pbl_arabic_base_codepoint('a'), 'a');
}

PBL_TEST(arabic_shaping, shape_pair_consumes_alef) {
  bool consumed = false;
  uint32_t cp = pbl_arabic_shape_pair(0, 0x0644 /* Lam */, 0x0627 /* Alef */, &consumed);
  pbl_test_assert_eq(cp, 0xFEFB); // isolated Lam-Alef
  pbl_test_assert(consumed);

  consumed = true; // ensure it gets cleared
  cp = pbl_arabic_shape_pair(0, 0x0628 /* Beh */, 0x0644 /* Lam */, &consumed);
  pbl_test_assert(!consumed);
  pbl_test_assert_eq(cp, pbl_arabic_shape_codepoint(0, 0x0628, 0x0644));
}

// "گپ" = Gaf + Peh: Persian letters join like Arabic ones.
PBL_TEST(arabic_shaping, persian_gaf_peh) {
  uint32_t cps[8];
  size_t n = prv_shape("\xDA\xAF\xD9\xBE", cps, 8);
  pbl_test_assert_eq(n, 2);
  pbl_test_assert_eq(cps[0], 0xFB94); // Gaf initial
  pbl_test_assert_eq(cps[1], 0xFB57); // Peh final
}

// "چیز" = Tcheh + Farsi Yeh + Zain: Farsi Yeh takes its medial form.
PBL_TEST(arabic_shaping, persian_tcheh_farsi_yeh) {
  uint32_t cps[8];
  size_t n = prv_shape("\xDA\x86\xDB\x8C\xD8\xB2", cps, 8);
  pbl_test_assert_eq(n, 3);
  pbl_test_assert_eq(cps[0], 0xFB7C); // Tcheh initial
  pbl_test_assert_eq(cps[1], 0xFBFF); // Farsi Yeh medial
  pbl_test_assert_eq(cps[2], 0xFEB0); // Zain final
}

// "سکه" = Seen + Keheh + Heh: Keheh joins on both sides.
PBL_TEST(arabic_shaping, persian_keheh_medial) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD8\xB3\xDA\xA9\xD9\x87", cps, 8);
  pbl_test_assert_eq(n, 3);
  pbl_test_assert_eq(cps[0], 0xFEB3); // Seen initial
  pbl_test_assert_eq(cps[1], 0xFB91); // Keheh medial
  pbl_test_assert_eq(cps[2], 0xFEEA); // Heh final
}

// "مژه" = Meem + Jeh + Heh: Jeh joins only to the right, so Heh stands alone.
PBL_TEST(arabic_shaping, persian_jeh_right_joining) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD9\x85\xDA\x98\xD9\x87", cps, 8);
  pbl_test_assert_eq(n, 3);
  pbl_test_assert_eq(cps[0], 0xFEE3); // Meem initial
  pbl_test_assert_eq(cps[1], 0xFB8B); // Jeh final
  pbl_test_assert_eq(cps[2], 0xFEE9); // Heh isolated
}

// "خانۀ" ends with Heh with Yeh above, which joins only to the right.
PBL_TEST(arabic_shaping, persian_heh_yeh_above) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD8\xAE\xD8\xA7\xD9\x86\xDB\x80", cps, 8);
  pbl_test_assert_eq(n, 4);
  pbl_test_assert_eq(cps[2], 0xFEE7); // Noon initial
  pbl_test_assert_eq(cps[3], 0xFBA5); // Heh with Yeh above final
}

// "می‌روم": the zero-width non-joiner (U+200C) stops Farsi Yeh from joining
// forward and is kept in place.
PBL_TEST(arabic_shaping, persian_zwnj_breaks_join) {
  uint32_t cps[8];
  size_t n = prv_shape("\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB1\xD9\x88\xD9\x85", cps, 8);
  pbl_test_assert_eq(n, 6);
  pbl_test_assert_eq(cps[0], 0xFEE3); // Meem initial
  pbl_test_assert_eq(cps[1], 0xFBFD); // Farsi Yeh final
  pbl_test_assert_eq(cps[2], 0x200C); // ZWNJ kept
  pbl_test_assert_eq(cps[3], 0xFEAD); // Reh isolated
  pbl_test_assert_eq(cps[4], 0xFEED); // Waw isolated
  pbl_test_assert_eq(cps[5], 0xFEE1); // Meem isolated
}
