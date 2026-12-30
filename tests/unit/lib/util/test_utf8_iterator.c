/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "utf8_test_data.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <pbl/util/iterator.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>

// Stubs
///////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////
// Tests

PBL_TEST(utf8_iterator, decode_test_string_empty) {
  bool success = false;
  pbl_utf8_get_bounds(&success, "");
  pbl_test_assert(success);
}

//! Decode ASCII char
PBL_TEST(utf8_iterator, decode_test_single_codepoint_string_single_byte) {
  // Mutable types
  Iterator utf8_iter;
  struct pbl_utf8_iter_state utf8_iter_state;

  // Immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "A");
  pbl_test_assert(utf8_bounds.end - utf8_bounds.start == 1);
  pbl_test_assert(success);

  // Init mutable types
  pbl_utf8_iter_init(&utf8_iter, &utf8_iter_state, &utf8_bounds, utf8_bounds.start);

  // Tests
  pbl_test_assert(!iter_next(&utf8_iter));
  pbl_test_assert(!iter_next(&utf8_iter));
  pbl_test_assert(!iter_next(&utf8_iter));
}

//! Decode multi-byte char
PBL_TEST(utf8_iterator, decode_test_single_codepoint_string_multi_byte) {
  // Mutable types
  Iterator utf8_iter;
  struct pbl_utf8_iter_state utf8_iter_state;

  // Immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "\xc3\xb0");
  pbl_test_assert(utf8_bounds.end - utf8_bounds.start == 2);
  pbl_test_assert(success);

  // Init mutable types
  pbl_utf8_iter_init(&utf8_iter, &utf8_iter_state, &utf8_bounds, utf8_bounds.start);

  // Tests
  pbl_test_assert(!iter_next(&utf8_iter));
  pbl_test_assert(!iter_next(&utf8_iter));
  pbl_test_assert(!iter_next(&utf8_iter));
}

PBL_TEST(utf8_iterator, decode_valid_string) {
  // Mutable types
  Iterator utf8_iter;
  struct pbl_utf8_iter_state utf8_iter_state;

  // Immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, s_valid_test_string);
  pbl_test_assert(success);

  const int NUM_VALID_CODEPOINTS = sizeof(s_valid_test_codepoints) / sizeof(uint32_t);

  // Init mutable types
  pbl_utf8_iter_init(&utf8_iter, &utf8_iter_state, &utf8_bounds, utf8_bounds.start);

  // Tests
  int i = 0;
  do {
    pbl_test_assert(utf8_iter_state.current < utf8_bounds.end);
    pbl_test_assert(i < NUM_VALID_CODEPOINTS);

    uint32_t decoded_codepoint = utf8_iter_state.codepoint;
    uint32_t actual_codepoint = s_valid_test_codepoints[i];

    pbl_test_assert_eq(decoded_codepoint, actual_codepoint);

    ++i;
  } while (iter_next(&utf8_iter));
  pbl_test_assert(!iter_next(&utf8_iter));

  pbl_test_assert(i == NUM_VALID_CODEPOINTS);
  pbl_test_assert(utf8_iter_state.current == utf8_bounds.end);
  pbl_test_assert(*utf8_iter_state.current == '\0');
  pbl_test_assert(utf8_iter_state.codepoint == 0);
}

PBL_TEST(utf8_iterator, decode_valid_string_backwards) {
  // Mutable types
  Iterator utf8_iter;
  struct pbl_utf8_iter_state utf8_iter_state;

  // Immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, s_valid_test_string);
  pbl_test_assert(success);

  const int NUM_VALID_CODEPOINTS = sizeof(s_valid_test_codepoints) / sizeof(uint32_t);

  // Init mutable types
  pbl_utf8_iter_init(&utf8_iter, &utf8_iter_state, &utf8_bounds, utf8_bounds.end);

  // Tests
  int i = NUM_VALID_CODEPOINTS;
  while (iter_prev(&utf8_iter)) {
    pbl_test_assert(utf8_iter_state.current >= utf8_bounds.start);
    pbl_test_assert(i > 0);

    uint32_t decoded_codepoint = utf8_iter_state.codepoint;
    uint32_t actual_codepoint = s_valid_test_codepoints[i - 1];

    pbl_test_assert_eq(decoded_codepoint, actual_codepoint);
    --i;
  };

  pbl_test_assert(i == 0);
  pbl_test_assert(utf8_iter_state.current == utf8_bounds.start);
  pbl_test_assert(utf8_iter_state.codepoint == 0);
}

static void *s_context;

static int s_each_count = 0;

static bool prv_each_codepoint(int index, uint32_t codepoint, void *context) {
  static int s_index = 0;
  static uint32_t s_codes[] = {0xf0, 'a'};
  pbl_test_assert_eq(s_codes[index], codepoint);
  pbl_test_assert_eq(s_index++, index);
  pbl_test_assert_ptr_eq(context, &s_context);
  s_each_count++;
  return true;
}

PBL_TEST(utf8_iterator, each_codepoint) {
  void *context = &s_context;
  const char *str =
      "\xc3\xb0"
      "a";
  s_each_count = 0;
  pbl_test_assert(pbl_utf8_each_codepoint(str, prv_each_codepoint, context));
  pbl_test_assert_eq(s_each_count, 2);
}

static bool prv_each_codepoint_break(int index, uint32_t codepoint, void *context) {
  static int s_index = 0;
  static uint32_t s_codes[] = {'a', 'b', 'c', 'd', 'e'};
  pbl_test_assert_eq(s_index++, index);
  pbl_test_assert_eq(s_codes[index], codepoint);
  pbl_test_assert_ptr_eq(context, &s_context);
  s_each_count++;
  return (index != 2);
}

PBL_TEST(utf8_iterator, each_codepoint_break) {
  void *context = &s_context;
  const char *str = "abcde";
  s_each_count = 0;
  pbl_test_assert(pbl_utf8_each_codepoint(str, prv_each_codepoint_break, context));
  pbl_test_assert_eq(s_each_count, 3);
}

PBL_TEST(utf8_iterator, each_codepoint_invalid) {
  void *context = &s_context;
  const char *str = "\xc3\x28";
  s_each_count = 0;
  pbl_test_assert(!pbl_utf8_each_codepoint(str, prv_each_codepoint, context));
  pbl_test_assert_eq(s_each_count, 0);
}

PBL_TEST(utf8_iterator, each_codepoint_empty_string) {
  void *context = (void *)(uintptr_t)0x42;
  const char *str = "";
  s_each_count = 0;
  pbl_test_assert(pbl_utf8_each_codepoint(str, prv_each_codepoint, context));
  pbl_test_assert_eq(s_each_count, 0);
}
