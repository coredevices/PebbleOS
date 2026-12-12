/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/process_management/pebble_process_md.h>

PBL_TEST(pebble_app_info, simple) {
  pbl_test_assert(version_compare((Version){5, 1}, (Version){5, 1}) == 0);
  pbl_test_assert(version_compare((Version){5, 2}, (Version){5, 1}) > 0);
  pbl_test_assert(version_compare((Version){5, 0}, (Version){5, 1}) < 0);

  pbl_test_assert(version_compare((Version){4, 2}, (Version){5, 1}) < 0);
  pbl_test_assert(version_compare((Version){6, 0}, (Version){5, 1}) > 0);
}

PBL_TEST(pebble_app_info, sizes_ignore_high_bytes_before_0x10_01) {
  // Older binaries have linker padding where the high bytes now sit
  const PebbleProcessInfo info = {
    .struct_version = {0x10, 0x00},
    .load_size = 0xd78c,
    .virtual_size = 0xeaf3,
    .load_size_hi = 0xaa,
    .virtual_size_hi = 0x55,
  };

  pbl_test_assert_eq(process_info_get_load_size(&info), 0xd78c);
  pbl_test_assert_eq(process_info_get_virtual_size(&info), 0xeaf3);
}

PBL_TEST(pebble_app_info, sizes_ignore_high_bytes_in_legacy_headers) {
  const PebbleProcessInfo info = {
    .struct_version = {0x08, 0x02},
    .load_size = 0x1234,
    .virtual_size = 0x5678,
    .load_size_hi = 0x01,
    .virtual_size_hi = 0x01,
  };

  pbl_test_assert_eq(process_info_get_load_size(&info), 0x1234);
  pbl_test_assert_eq(process_info_get_virtual_size(&info), 0x5678);
}

PBL_TEST(pebble_app_info, sizes_use_high_bytes_from_0x10_01) {
  const PebbleProcessInfo info = {
    .struct_version = {0x10, 0x01},
    .load_size = 0x2c00,
    .virtual_size = 0x8000,
    .load_size_hi = 0x01,
    .virtual_size_hi = 0x01,
  };

  pbl_test_assert_eq(process_info_get_load_size(&info), 0x12c00);
  pbl_test_assert_eq(process_info_get_virtual_size(&info), 0x18000);
}

PBL_TEST(pebble_app_info, sizes_below_64k_read_the_same_in_0x10_01) {
  const PebbleProcessInfo info = {
    .struct_version = {0x10, 0x01},
    .load_size = 0xd78c,
    .virtual_size = 0xeaf3,
  };

  pbl_test_assert_eq(process_info_get_load_size(&info), 0xd78c);
  pbl_test_assert_eq(process_info_get_virtual_size(&info), 0xeaf3);
}
