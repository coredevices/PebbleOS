/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl_test.h>
#include <services/music/ams_util.h>

// Stubs
///////////////////////////////////////////////////////////

// Helpers
///////////////////////////////////////////////////////////

static char s_results[10][32];
static uint32_t s_results_lengths[10];
static uint8_t s_results_count;
static uint32_t s_max_results_count;

static bool prv_result_callback(const char *value, uint32_t value_length, uint32_t index,
                                void *context) {
  strcpy(s_results[s_results_count], value);
  s_results_lengths[s_results_count] = value_length;
  pbl_test_assert_eq(index, s_results_count);
  ++s_results_count;

  return (s_max_results_count > s_results_count);
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(ams_util) {
  memset(s_results, 0, sizeof(s_results));
  s_results_count = 0;
  s_max_results_count = ~0;
}

PBL_TEST_TEARDOWN(ams_util) {
}

// ams_util_float_string_parse() tests
///////////////////////////////////////////////////////////

#define assert_float_parse(in, mul, succeeds, expected_result)                                     \
  {                                                                                                \
    const char *input = (const char *)in;                                                          \
    const uint32_t input_length = input ? sizeof(in) : 0;                                          \
    const uint32_t multiplier = mul;                                                               \
    int32_t result = 0;                                                                            \
    pbl_test_assert_eq(                                                                            \
        (bool)(succeeds),                                                                          \
        (bool)(ams_util_float_string_parse((const char *)in, input_length, multiplier, &result))); \
    if (succeeds) {                                                                                \
      pbl_test_assert_eq(result, expected_result);                                                 \
    }                                                                                              \
  }

PBL_TEST(ams_util, float_string_parse_negative_number) {
  // "-1" * 3
  assert_float_parse("-1", 3, true, -1 * 3);
}

PBL_TEST(ams_util, float_string_parse_only_minus_sign) {
  // "-" * 3
  assert_float_parse("-", 3, false, 0);
}

PBL_TEST(ams_util, float_string_parse_negative_number_nothing_before_separator) {
  // "-.1" * 30
  assert_float_parse("-.1", 30, true, -3);
}

PBL_TEST(ams_util, float_string_parse_multiple_minuses) {
  // "--.1" * 30
  assert_float_parse("--.1", 30, false, 0);
}

PBL_TEST(ams_util, float_string_parse_null) {
  // NULL * 3
  assert_float_parse(nullptr, 3, false, 0);
}

PBL_TEST(ams_util, float_string_parse_not_zero_terminated) {
  uint8_t buffer[] = {'1'};
  assert_float_parse(buffer, 3, true, 3);
}

PBL_TEST(ams_util, float_string_parse_null_in_the_middle) {
  uint8_t buffer[] = {'1', 0, '2'};
  assert_float_parse(buffer, 3, true, 3);
}

PBL_TEST(ams_util, float_string_parse_empty_string) {
  // "" * 3
  assert_float_parse("", 3, false, 0);
}

PBL_TEST(ams_util, float_string_parse_not_a_number) {
  // "hello" * 3
  assert_float_parse("hello", 3, false, 0);
  // " " * 3
  assert_float_parse(" ", 3, false, 0);
}

PBL_TEST(ams_util, float_string_parse_no_fraction) {
  // "42" * 3
  assert_float_parse("42", 3, true, 42 * 3);
}

PBL_TEST(ams_util, float_string_parse_separator_but_no_fraction) {
  // "21." * 3
  assert_float_parse("21.", 3, true, 21 * 3);
}

PBL_TEST(ams_util, float_string_parse_comma_decimal_separator) {
  // "1.23456" * 3 is approx 3.7036800000000003, round up to 4
  assert_float_parse("1,23456", 3, true, 4);
}

PBL_TEST(ams_util, float_string_parse_period_decimal_separator) {
  // "1.23456" * 3 is approx 3.7036800000000003, round up to 4
  assert_float_parse("1.23456", 3, true, 4);
}

PBL_TEST(ams_util, float_string_parse_round_down) {
  // "0.74995" * 2 is approx 1.4999, round down to 1
  assert_float_parse("0.74995", 2, true, 1);
}

PBL_TEST(ams_util, float_string_parse_multiple_separators) {
  // "1.2.2" * 3
  assert_float_parse("1.2.2", 2, false, 0);
}

PBL_TEST(ams_util, float_string_positive_multiplier) {
  // "1.654321" * 33 is approx 54.592593, round up to 55
  assert_float_parse("1.654321", 33, true, 55);
}

PBL_TEST(ams_util, float_string_negative_multiplier) {
  // "1.987622" * -33 is approx -65.591526, round to -66
  assert_float_parse("1.987622", -33, true, -66);
}

PBL_TEST(ams_util, float_string_parse_overflow_positive) {
  // fails:
  // "2147483648" * 1
  assert_float_parse("2147483648", 1, false, 0);

  // succeeds:
  // "2147483647" * 1
  assert_float_parse("2147483647", 1, true, 2147483647);
}

PBL_TEST(ams_util, float_string_parse_overflow_negative) {
  // fails:
  // "-2147483649" * 1
  assert_float_parse("-2147483649", 1, false, 0);

  // succeeds:
  // "-2147483648" * 1
  assert_float_parse("-2147483648", 1, true, -2147483648);
  assert_float_parse("2147483648", -1, true, -2147483648);
}

// ams_util_csv_parse() tests
///////////////////////////////////////////////////////////

#define assert_result(idx, val, len)               \
  ;                                                \
  pbl_test_assert_eq(len, s_results_lengths[idx]); \
  pbl_test_assert_eq(memcmp(val, s_results[idx], len), 0);

PBL_TEST(ams_util, csv_empty_string) {
  const char empty_string[] = "";
  const uint8_t count =
      ams_util_csv_parse(empty_string, sizeof(empty_string), nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 1);
  pbl_test_assert_eq(count, 1);
  pbl_test_assert_str_eq(empty_string, s_results[0]);
}

PBL_TEST(ams_util, csv_empty_values) {
  const char one_value[] = ",";
  const uint8_t count =
      ams_util_csv_parse(one_value, sizeof(one_value), nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 2);
  pbl_test_assert_eq(count, 2);
  assert_result(0, "", 0);
  assert_result(1, "", 0);
}

PBL_TEST(ams_util, csv_null) {
  const uint8_t count = ams_util_csv_parse(nullptr, 0, nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 0);
  pbl_test_assert_eq(count, 0);
}

PBL_TEST(ams_util, csv_one_value) {
  const char one_value[] = "A";
  const uint8_t count =
      ams_util_csv_parse(one_value, sizeof(one_value), nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 1);
  pbl_test_assert_eq(count, 1);
  pbl_test_assert_str_eq(one_value, s_results[0]);
}

PBL_TEST(ams_util, csv_multiple_values) {
  const char multi_values[] = "A,B,C";
  const uint8_t count =
      ams_util_csv_parse(multi_values, sizeof(multi_values), nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 3);
  pbl_test_assert_eq(count, 3);
  assert_result(0, "A", 1);
  assert_result(1, "B", 1);
  assert_result(2, "C", 1);
}

PBL_TEST(ams_util, csv_stop_after_one_value) {
  const char multi_values[] = "A,B,C";
  s_max_results_count = 1;
  const uint8_t count =
      ams_util_csv_parse(multi_values, sizeof(multi_values), nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 1);
  pbl_test_assert_eq(count, 1);
  assert_result(0, "A", 1);
}

PBL_TEST(ams_util, csv_null_in_the_middle) {
  const char null_middle_value[] = "A\x00 BCD,1234";
  pbl_test_assert(sizeof(null_middle_value) > 2);
  const uint8_t count = ams_util_csv_parse(null_middle_value, sizeof(null_middle_value), nullptr,
                                           prv_result_callback);
  pbl_test_assert_eq(s_results_count, 1);
  pbl_test_assert_eq(count, 1);
  assert_result(0, "A", 1);
}

PBL_TEST(ams_util, csv_buffer_not_zero_terminated) {
  const char one_value[] = "ABCDEF";
  pbl_test_assert(sizeof(one_value) > 2);
  const uint8_t count = ams_util_csv_parse(
      one_value, sizeof(one_value) - 1 /* omit zero terminator */, nullptr, prv_result_callback);
  pbl_test_assert_eq(s_results_count, 1);
  pbl_test_assert_eq(count, 1);
  assert_result(0, "ABCDEF", 6);
}
