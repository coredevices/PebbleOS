/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl_test.h>
#include <popups/phone_formatting.h>

// Stubs
///////////////////////////////////////////////////////////

// Tests
///////////////////////////////////////////////////////////

#define NAME_LENGTH 32
#define E_ACUTE     "\xc3\x89"

static const char GUARD_CHAR = 'F';
static const char *GUARD_REFERENCE = "FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF";

PBL_TEST(phone_formatting, name_single) {
  char dest[NAME_LENGTH];
  phone_format_caller_name("Katharine", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine");
}

PBL_TEST(phone_formatting, name_multiple) {
  char dest[NAME_LENGTH];
  phone_format_caller_name("Katharine Claire Berry", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine C. B.");
}

PBL_TEST(phone_formatting, name_double_space) {
  char dest[NAME_LENGTH];
  phone_format_caller_name("Katharine  Berry", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine B.");
}

PBL_TEST(phone_formatting, name_trailing_space) {
  char dest[NAME_LENGTH];
  phone_format_caller_name("Katharine Berry ", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine B.");

  memset(dest, 0, NAME_LENGTH);
  phone_format_caller_name("Katharine Berry  ", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine B.");
}

PBL_TEST(phone_formatting, single_name_trailing_space) {
  char dest[NAME_LENGTH];
  phone_format_caller_name("Katharine ", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine");

  memset(dest, 0, NAME_LENGTH);
  phone_format_caller_name("Katharine  ", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Katharine");
}

PBL_TEST(phone_formatting, multibyte_initial) {
  char dest[NAME_LENGTH];

  phone_format_caller_name("Donut " E_ACUTE "clair", dest, NAME_LENGTH);

  pbl_test_assert_str_eq(dest, "Donut " E_ACUTE ".");
}

PBL_TEST(phone_formatting, overflowing_single_name) {
  const size_t buffer_length = 10;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  phone_format_caller_name("Pankajavalli", dest, buffer_length);

  pbl_test_assert_str_eq(dest, "Pankajava");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, NAME_LENGTH - buffer_length);
}

PBL_TEST(phone_formatting, overflowing_first_name) {
  const size_t buffer_length = 10;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  phone_format_caller_name("Pankajavalli Balamarugan", dest, buffer_length);

  pbl_test_assert_str_eq(dest, "Pankajava");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, NAME_LENGTH - buffer_length);
}

PBL_TEST(phone_formatting, overflowing_space) {
  const size_t buffer_length = 10;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  phone_format_caller_name("Katharine Berry", dest, buffer_length);

  pbl_test_assert_str_eq(dest, "Katharine");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, buffer_length);
}

PBL_TEST(phone_formatting, overflowing_initial) {
  const size_t buffer_length = 12;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  phone_format_caller_name("Katharine Berry", dest, buffer_length);

  pbl_test_assert_str_eq(dest, "Katharine");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, buffer_length);
}

PBL_TEST(phone_formatting, overflowing_multibyte_initial) {
  const size_t buffer_length = 9;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  // This wouldn't overflow if E_ACUTE was one byte.
  phone_format_caller_name("Donut " E_ACUTE "clair", dest, buffer_length);

  pbl_test_assert_str_eq(dest, "Donut");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, NAME_LENGTH - buffer_length);
}

PBL_TEST(phone_formatting, full_name) {
  char dest[NAME_LENGTH];

  pbl_test_assert(phone_format_caller_name_full("Katharine Claire Berry", dest, NAME_LENGTH));
  pbl_test_assert_str_eq(dest, "Katharine Claire Berry");
}

PBL_TEST(phone_formatting, full_name_spaces) {
  char dest[NAME_LENGTH];

  pbl_test_assert(phone_format_caller_name_full("  Katharine   Berry  ", dest, NAME_LENGTH));
  pbl_test_assert_str_eq(dest, "Katharine Berry");

  pbl_test_assert(phone_format_caller_name_full("   ", dest, NAME_LENGTH));
  pbl_test_assert_str_eq(dest, "");
}

PBL_TEST(phone_formatting, full_name_multibyte) {
  char dest[NAME_LENGTH];

  pbl_test_assert(phone_format_caller_name_full("Donut " E_ACUTE "clair", dest, NAME_LENGTH));
  pbl_test_assert_str_eq(dest, "Donut " E_ACUTE "clair");
}

PBL_TEST(phone_formatting, full_name_exact_fit) {
  const size_t buffer_length = 16;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  // 15 bytes and a null, the trailing space does not count.
  pbl_test_assert(phone_format_caller_name_full("Katharine Berry ", dest, buffer_length));
  pbl_test_assert_str_eq(dest, "Katharine Berry");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, NAME_LENGTH - buffer_length);
}

PBL_TEST(phone_formatting, full_name_overflowing) {
  const size_t buffer_length = 15;
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  pbl_test_assert(!phone_format_caller_name_full("Katharine Berry", dest, buffer_length));
  pbl_test_assert_str_eq(dest, "");
  pbl_test_assert_mem_eq(dest + buffer_length, GUARD_REFERENCE, NAME_LENGTH - buffer_length);
}

PBL_TEST(phone_formatting, full_name_empty_buffer) {
  char dest[NAME_LENGTH];
  memset(dest, GUARD_CHAR, NAME_LENGTH);

  pbl_test_assert(!phone_format_caller_name_full("Katharine", dest, 0));
  pbl_test_assert_mem_eq(dest, GUARD_REFERENCE, NAME_LENGTH);
}

PBL_TEST(phone_formatting, phone_number_intl_std) {
  char test_number[] = "+55 408-555-1212";
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "+55 408\n555-1212");
}

PBL_TEST(phone_formatting, phone_number_intl_parens) {
  char test_number[] = "+55 (408) 555-1212";
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "+55 (408)\n555-1212");
}

PBL_TEST(phone_formatting, phone_number_long_distance_parens) {
  char test_number[] = "(608) 555-1212"; // typical format on android
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "(608)\n555-1212");
}

PBL_TEST(phone_formatting, phone_number_long_distance_parens_plus) {
  char test_number[] = "+1 (608) 555-1212"; // typical format on iOS
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "+1 (608)\n555-1212");
}

PBL_TEST(phone_formatting, phone_number_long_distance_parens_plus_leading_ltor_ancs) {
  char test_number[] = "+1 (608) 555-1212"; // typical format on iOS
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "+1 (608)\n555-1212");
}

PBL_TEST(phone_formatting, phone_number_long_distance_uk) {
  char test_number[] = "12345-123456";
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "12345\n123456");
}

PBL_TEST(phone_formatting, phone_number_intl_germany) {
  char test_number[] = "+49 030 90 26 0"; // Berlin, Rotes Rathaus
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "+49 030\n90 26 0");
}

PBL_TEST(phone_formatting, phone_number_std_germany) {
  char test_number[] = "030 90 26 0"; // Berlin, Rotes Rathaus
  int dest_len = sizeof(test_number) + 1;
  char *dest = malloc(dest_len); // malloc'd memory is checked by AddressSanitizer

  phone_format_phone_number(test_number, dest, dest_len);

  pbl_test_assert_str_eq(dest, "030 90 26 0");
}
