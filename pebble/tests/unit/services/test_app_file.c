/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl_test.h>
#include <pebble/services/process_management/app_file.h>

static void assert_file_name(const char *vector, AppInstallId app_id, const char *suffix) {
  char buf[42];
  snprintf(buf, sizeof(buf), "@%08" PRIx32 "/%s", (uint32_t)app_id, suffix);
  pbl_test_assert_str_eq(vector, buf);
}

// Tests for app_file_name_make()

static void assert_app_file_name_make(AppInstallId app_id, const char *suffix) {
  char buf[42];
  memset(buf, 'X', sizeof(buf));
  buf[41] = '\0';
  app_file_name_make(buf, sizeof(buf), app_id, suffix, strlen(suffix));
  assert_file_name(buf, app_id, suffix);
}

PBL_TEST(app_file, name_make_simple_1) {
  assert_app_file_name_make(1, "app");
}

PBL_TEST(app_file, name_make_simple_2) {
  assert_app_file_name_make(7, "app_app");
}

PBL_TEST(app_file, name_make_hex_1) {
  assert_app_file_name_make(0x5abc, "woop");
}

PBL_TEST(app_file, name_make_hex_2) {
  assert_app_file_name_make(0x12345, "looks_like_decimal");
}

PBL_TEST(app_file, name_make_negative) {
  assert_app_file_name_make(-42, "builtin_app");
}

PBL_TEST(app_file, name_make_pseudo_directory) {
  assert_app_file_name_make(76, "not/really/a/path");
  ;
}

PBL_TEST(app_file, name_make_no_suffix) {
  assert_app_file_name_make(54321, "");
  ;
}

PBL_TEST(app_file, name_make_buf_just_big_enough) {
  char buf[12];
  app_file_name_make(buf, sizeof(buf), 123, "a", 1);
}

PBL_TEST(app_file, name_make_buf_too_small_for_suffix) {
  char buf[12];
  pbl_test_assert_panic(app_file_name_make(buf, sizeof(buf), 123, "ab", 2));
}

PBL_TEST(app_file, name_make_buf_too_small_for_prefix) {
  char buf[10];
  pbl_test_assert_panic(app_file_name_make(buf, sizeof(buf), 123, "", 0));
}

// Tests for is_app_file_name()

PBL_TEST(app_file, is_app_file_name_simple) {
  pbl_test_assert(is_app_file_name("@00000001/abc") == true);
}

PBL_TEST(app_file, is_app_file_name_hex) {
  pbl_test_assert(is_app_file_name("@abcdef01/abc") == true);
}

PBL_TEST(app_file, is_app_file_name_negative) {
  pbl_test_assert(is_app_file_name("@feedface/abc") == true);
}

PBL_TEST(app_file, is_app_file_name_obviously_false) {
  pbl_test_assert(is_app_file_name("appdb") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_1) {
  pbl_test_assert(is_app_file_name("@1234567/abc") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_2) {
  pbl_test_assert(is_app_file_name("12345678/abc") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_3) {
  pbl_test_assert(is_app_file_name("@12345678\\foo") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_4) {
  pbl_test_assert(is_app_file_name("@abcdefg1/def") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_5) {
  pbl_test_assert(is_app_file_name("?01234567/ghi") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_6) {
  pbl_test_assert(is_app_file_name("A12345678/jkl") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_7) {
  pbl_test_assert(is_app_file_name("@12345678.foo") == false);
}

PBL_TEST(app_file, is_app_file_name_tricky_false_8) {
  pbl_test_assert(is_app_file_name("@123456780bar") == false);
}

// Tests for app_file_get_app_id()

PBL_TEST(app_file, get_app_id_simple) {
  pbl_test_assert_eq(app_file_get_app_id("@00000001/abc"), 1);
}

PBL_TEST(app_file, get_app_id_invalid_1) {
  pbl_test_assert_eq(app_file_get_app_id("pindb"), INSTALL_ID_INVALID);
}

PBL_TEST(app_file, get_app_id_invalid_2) {
  pbl_test_assert_eq(app_file_get_app_id("@abcdefg0/foo"), INSTALL_ID_INVALID);
}

PBL_TEST(app_file, get_app_id_hex) {
  pbl_test_assert_eq(app_file_get_app_id("@01cba987/nums"), 0x01cba987);
}

PBL_TEST(app_file, get_app_id_negative) {
  pbl_test_assert_eq(app_file_get_app_id("@ffffffe9/asdf"), -23);
}
