/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "utf8_test_data.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/utf8_string.h>

#include <pbl_test.h>

// Stubs
///////////////////////////////////////////////////////////

// Tests
///////////////////////////////////////////////////////////

PBL_TEST(utf8, decode_test_string_valid) {
  static const int NUM_VALID_CODEPOINTS = sizeof(s_valid_test_codepoints) / sizeof(uint32_t);

  bool is_valid = pbl_utf8_is_valid_string(s_valid_test_string);
  pbl_test_assert(is_valid);

  uint8_t *valid_test_string_utf8 = (uint8_t *)s_valid_test_string;

  for (int i = 0; i < NUM_VALID_CODEPOINTS; ++i) {
    uint32_t decoded_codepoint = pbl_utf8_peek_codepoint(valid_test_string_utf8, nullptr);
    uint32_t actual_codepoint = s_valid_test_codepoints[i];
    pbl_test_assert_eq(decoded_codepoint, actual_codepoint);
    valid_test_string_utf8 = pbl_utf8_get_next(valid_test_string_utf8);
  }
}

PBL_TEST(utf8, decode_malformed_test_string) {
  bool success = false;
  pbl_utf8_get_bounds(&success, s_malformed_test_string);
  pbl_test_assert(!success);

  uint8_t *malformed_test_string_utf8 = (uint8_t *)s_malformed_test_string;

  for (int i = 0; i < (UTF8_TEST_MALFORMED_CODEPOINT_INDEX - 1); i++) {
    uint32_t decoded_codepoint = pbl_utf8_peek_codepoint(malformed_test_string_utf8, nullptr);
    uint32_t actual_codepoint = s_valid_test_codepoints[i];
    pbl_test_assert_eq(decoded_codepoint, actual_codepoint);
    malformed_test_string_utf8 = pbl_utf8_get_next(malformed_test_string_utf8);
  }

  // When we decode the invalid codepoint, it should return an invalid stream
  // error and set the pointer to the stream to be null
  pbl_test_assert_eq(pbl_utf8_peek_codepoint(malformed_test_string_utf8, nullptr), 0);
  pbl_test_assert_msg(*malformed_test_string_utf8 == 0xcd,
                      "Failed to invalidate an invalid UTF-8 test string");
}

PBL_TEST(utf8, decode_all_gothic_codepoints) {
  static const int NUM_GOTHIC_CODEPOINTS = sizeof(s_valid_gothic_codepoints) / sizeof(uint32_t);

  bool is_valid = pbl_utf8_is_valid_string(s_valid_gothic_codepoints_string);
  pbl_test_assert(is_valid);

  uint8_t *valid_gothic_codepoints_utf8 = (uint8_t *)s_valid_gothic_codepoints_string;

  for (int i = 0; i < NUM_GOTHIC_CODEPOINTS; i++) {
    uint32_t decoded_codepoint = pbl_utf8_peek_codepoint(valid_gothic_codepoints_utf8, nullptr);
    uint32_t actual_codepoint = s_valid_gothic_codepoints[i];
    pbl_test_assert_eq(decoded_codepoint, actual_codepoint);
    valid_gothic_codepoints_utf8 = pbl_utf8_get_next(valid_gothic_codepoints_utf8);
  }
}

PBL_TEST(utf8, emoji_codepoints) {
  pbl_test_assert(pbl_utf8_is_valid_string("\xF0\x9F\x98\x84"));
  pbl_test_assert(pbl_utf8_is_valid_string("😃"));
}

PBL_TEST(utf8, copy_single_byte_char) {
  uint8_t dest[5];
  memset(dest, 0, 5);

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)"hello", 5);
  pbl_test_assert_eq(copied, 1);
  pbl_test_assert_str_eq((char *)dest, "h");
}

PBL_TEST(utf8, copy_multibyte_char) {
  uint8_t dest[5];
  memset(dest, 0, 5);

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)NIHAO, 5);

  pbl_test_assert_eq(copied, NIHAO_FIRST_CHARACTER_BYTES);
  pbl_test_assert_str_eq((char *)dest, NIHAO_FIRST_CHARACTER);
}

PBL_TEST(utf8, copy_insufficient_space) {
  uint8_t dest[5];
  dest[0] = 0;

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)NIHAO, 2);
  pbl_test_assert_eq(copied, 0);
  pbl_test_assert_str_eq((char *)dest, "");
}

PBL_TEST(utf8, copy_fill_buffer) {
  uint8_t dest[5];
  memset(dest, 0, 5);

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)NIHAO, 3);
  pbl_test_assert_eq(copied, NIHAO_FIRST_CHARACTER_BYTES);
  pbl_test_assert_str_eq((char *)dest, NIHAO_FIRST_CHARACTER);
}

PBL_TEST(utf8, copy_last_character) {
  uint8_t dest[5];
  memset(dest, 0, 5);

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)NIHAO_FIRST_CHARACTER, 5);

  pbl_test_assert_eq(copied, NIHAO_FIRST_CHARACTER_BYTES);
  pbl_test_assert_str_eq((char *)dest, NIHAO_FIRST_CHARACTER);
}

PBL_TEST(utf8, copy_invalid_last_character) {
  uint8_t dest[5];
  memset(dest, 0, 5);

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)"\xf0", 5);

  pbl_test_assert_eq(copied, 0);
  pbl_test_assert_str_eq((char *)dest, "");
}

PBL_TEST(utf8, invalid_character) {
  uint8_t dest[5];
  memset(dest, 0, 5);

  size_t copied = pbl_utf8_copy_character(dest, (uint8_t *)"\xf0hi", 5);

  pbl_test_assert_eq(copied, 0);
  pbl_test_assert_str_eq((char *)dest, "");
}

PBL_TEST(utf8, get_size_truncate) {
  pbl_test_assert_eq(0, pbl_utf8_get_size_truncate("", 1));
  pbl_test_assert_eq(0, pbl_utf8_get_size_truncate("", 100));
  pbl_test_assert_eq(0, pbl_utf8_get_size_truncate(" ", 1));
  pbl_test_assert_eq(2, pbl_utf8_get_size_truncate("ab", 3));
  pbl_test_assert_eq(2, pbl_utf8_get_size_truncate("abc", 3));
  pbl_test_assert_eq(17, pbl_utf8_get_size_truncate("Hello World! \xF0\x9F\x98\x84", 100));
  pbl_test_assert_eq(13, pbl_utf8_get_size_truncate("Hello World! \xF0\x9F\x98\x84", 17));
  pbl_test_assert_eq(16, pbl_utf8_get_size_truncate("Hello World! \xF0\x9F\x98", 17));
  pbl_test_assert_eq(13, pbl_utf8_get_size_truncate("Hello World! \xF0\x9F\x98\x84", 16));
  pbl_test_assert_panic(pbl_utf8_get_size_truncate("Hi", 0));
}

PBL_TEST(utf8, truncate_with_ellipsis) {
  // basic smoke test
  char *output_buffer = malloc(6);
  size_t trunc_size = pbl_utf8_truncate_with_ellipsis("WWWWWWWWWWWWWWW", output_buffer, 6);
  pbl_test_assert_str_eq(output_buffer, "WW\xe2\x80\xa6");
  pbl_test_assert_eq(trunc_size, 6);

  // test where max_length < ellipsis_length
  output_buffer = realloc(output_buffer, 3);
  trunc_size = pbl_utf8_truncate_with_ellipsis("Hey", output_buffer, 3);
  pbl_test_assert_eq(trunc_size, 0);

  // test where max_length == ellipsis_length
  output_buffer = realloc(output_buffer, 4);
  trunc_size = pbl_utf8_truncate_with_ellipsis("Hello", output_buffer, 4);
  pbl_test_assert_str_eq(output_buffer, "\xe2\x80\xa6");
  pbl_test_assert_eq(trunc_size, 4);

  // test where max_length == ellipsis_length + 1
  output_buffer = realloc(output_buffer, 5);
  trunc_size = pbl_utf8_truncate_with_ellipsis("Hello", output_buffer, 5);
  pbl_test_assert_str_eq(output_buffer, "H\xe2\x80\xa6");
  pbl_test_assert_eq(trunc_size, 5);

  // test that if we don't need to truncate, we don't
  output_buffer = realloc(output_buffer, 12);
  trunc_size = pbl_utf8_truncate_with_ellipsis("Hello there", output_buffer, 12);
  pbl_test_assert_str_eq(output_buffer, "Hello there");
  pbl_test_assert_eq(trunc_size, 12);

  // test that our utf8 support works properly and doesn't split multibyte characters
  output_buffer = realloc(output_buffer, 19);
  trunc_size =
      pbl_utf8_truncate_with_ellipsis("Hello World! \xF0\x9F\x98\x84 11111", output_buffer, 19);
  pbl_test_assert_str_eq(output_buffer, "Hello World! \xe2\x80\xa6");
  pbl_test_assert_eq(trunc_size, 17);
  free(output_buffer);
}
