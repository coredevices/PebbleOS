/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/string.h>

#include <pbl_test.h>

PBL_TEST_SETUP(string) {
}

PBL_TEST_TEARDOWN(string) {
}

PBL_TEST(string, strip_leading_whitespace) {
  const char *with_whitespace = "   hello, world";
  const char *without_whitespace = "hello, world";
  pbl_test_assert(strcmp(without_whitespace, string_strip_leading_whitespace(with_whitespace)) ==
                  0);

  const char *with_newlines = "\n\n\nbonjour, monde";
  const char *without_newlines = "bonjour, monde";
  pbl_test_assert(strcmp(without_newlines, string_strip_leading_whitespace(with_newlines)) == 0);

  const char *with_both = "\n\n  \n \nalbuquerque is a lovely town, not!\n";
  const char *with_neither = "albuquerque is a lovely town, not!\n";
  pbl_test_assert(strcmp(with_neither, string_strip_leading_whitespace(with_both)) == 0);
}

PBL_TEST(string, strip_trailing_whitespace) {
  char string_out[100];

  const char *with_whitespace = "hello, world   ";
  const char *without_whitespace = "hello, world";
  string_strip_trailing_whitespace(with_whitespace, string_out);
  pbl_test_assert(strcmp(without_whitespace, string_out) == 0);

  const char *with_newlines = "bonjour, monde\n\n\n";
  const char *without_newlines = "bonjour, monde";
  string_strip_trailing_whitespace(with_newlines, string_out);
  pbl_test_assert(strcmp(without_newlines, string_out) == 0);

  const char *with_both = "\n albuquerque is a lovely town, not!\n\n \n \n  ";
  const char *with_neither = "\n albuquerque is a lovely town, not!";
  string_strip_trailing_whitespace(with_both, string_out);
  pbl_test_assert(strcmp(with_neither, string_out) == 0);
}

PBL_TEST(string, test_concat_str_int) {
  char buf[32];

  concat_str_int("app", 1, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "app1");

  concat_str_int("app", 255, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "app255");

  concat_str_int("res_bank", 1, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "res_bank1");

  concat_str_int("res_bank", 255, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "res_bank255");

  concat_str_int("app", UINT32_MAX, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "app4294967295");

  memset(buf, 'x', sizeof(buf));
  concat_str_int("app", 12345, buf, 6);
  pbl_test_assert_str_eq(buf, "app12");
  pbl_test_assert_eq(buf[6], 'x');
}

PBL_TEST(string, test_safe_strcat) {
  char buf[8];

  memset(buf, 'x', sizeof(buf));
  strcpy(buf, "ab");
  safe_strcat(buf, "cd", 6);
  pbl_test_assert_str_eq(buf, "abcd");

  memset(buf, 'x', sizeof(buf));
  strcpy(buf, "ab");
  safe_strcat(buf, "cdefgh", 6);
  pbl_test_assert_str_eq(buf, "abcde");
  pbl_test_assert_eq(buf[6], 'x');

  memset(buf, 'x', sizeof(buf));
  strcpy(buf, "abcde");
  safe_strcat(buf, "f", 6);
  pbl_test_assert_str_eq(buf, "abcde");
  pbl_test_assert_eq(buf[6], 'x');
}

PBL_TEST(string, test_itoa_int) {
  char buf[32];

  itoa_int(0, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "0"));

  itoa_int(-0, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "0"));

  itoa_int(1, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "1"));

  itoa_int(-1, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "-1"));

  itoa_int(365, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "365"));

  itoa_int(-365, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "-365"));

  // max int32
  itoa_int(2147483647, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "2147483647"));

  // min int32
  itoa_int(-2147483647, buf, 10);
  pbl_test_assert(0 == strcmp(buf, "-2147483647"));
}

PBL_TEST(string, test_byte_stream_to_hex_string) {
  char result_buf[256]; // arbitrarily large

  const uint8_t byte_stream[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
  const char *expected_result_fwd = "00010203040506070809";
  const char *expected_result_bkwd = "09080706050403020100";

  // check that fwd decoding byte streams work
  byte_stream_to_hex_string(&result_buf[0], sizeof(result_buf), byte_stream, sizeof(byte_stream),
                            false);
  int res = strcmp(&result_buf[0], expected_result_fwd);
  pbl_test_assert(res == 0);

  // check that bkwd decoding bytes streams work
  byte_stream_to_hex_string(&result_buf[0], sizeof(result_buf), byte_stream, sizeof(byte_stream),
                            true);
  res = strcmp(&result_buf[0], expected_result_bkwd);
  pbl_test_assert(res == 0);

  // check that we truncate correctly if result buffer is too small
  // in this case lets make it so there is not enough space for the '\0' byte
  size_t truncated_size = sizeof(byte_stream) * 2;
  memset(result_buf, 0x00, sizeof(result_buf)); // reset buffer
  byte_stream_to_hex_string(&result_buf[0], truncated_size, byte_stream, sizeof(byte_stream),
                            false);
  res = memcmp(&result_buf[0], expected_result_fwd, strlen(expected_result_fwd) - 2);
  pbl_test_assert(res == 0 && result_buf[truncated_size - 1] == '\0');
}
