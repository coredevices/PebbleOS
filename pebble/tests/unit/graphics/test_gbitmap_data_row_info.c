/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>

// stubs

/////////////////////////////

PBL_TEST(gbitmap_data_row_info, get_info_rectangular) {
  uint8_t some_addr;
  GBitmap bmp = {
    .addr = &some_addr,
    .row_size_bytes = 123,
    .bounds = GRect(1, 2, 3, 4),
    .info.format = GBitmapFormat8Bit,
  };

  pbl_test_assert_eq(123, gbitmap_format_get_row_size_bytes(123, GBitmapFormat8Bit));
  pbl_test_assert_eq(123, gbitmap_get_bytes_per_row(&bmp));
  pbl_test_assert_ptr_eq(&some_addr + 0 * 123, gbitmap_get_data_row_info(&bmp, 0).data);
  pbl_test_assert_ptr_eq(&some_addr + 1 * 123, gbitmap_get_data_row_info(&bmp, 1).data);
  pbl_test_assert_eq(0, gbitmap_get_data_row_info(&bmp, 3).min_x);
  pbl_test_assert_eq(3, gbitmap_get_data_row_info(&bmp, 3).max_x);
}

PBL_TEST(gbitmap_data_row_info, get_info_circular) {
  uint8_t some_addr;
  GBitmapDataRowInfoInternal infos[] = {
    {.offset = 1, .min_x = 2, .max_x = 3},    // 0
    {.offset = 4, .min_x = 5, .max_x = 6},    // 1
    {.offset = 7, .min_x = 8, .max_x = 9},    // 2  // 0
    {.offset = 10, .min_x = 11, .max_x = 12}, // 3  // 1
    {.offset = 13, .min_x = 14, .max_x = 15}, // 4  // 2
    {.offset = 16, .min_x = 17, .max_x = 18}, // 5  // 3
  };
  GBitmap bmp = {
    .addr = &some_addr,
    .row_size_bytes = 123,
    .bounds = GRect(1, 2, 3, 4),
    .info.format = GBitmapFormat8BitCircular,
    .data_row_infos = infos,
  };

  pbl_test_assert_eq(0, gbitmap_format_get_row_size_bytes(123, GBitmapFormat8BitCircular));
  pbl_test_assert_eq(123, gbitmap_get_bytes_per_row(&bmp));
  pbl_test_assert_ptr_eq(&some_addr + 1, gbitmap_get_data_row_info(&bmp, 0).data);
  pbl_test_assert_ptr_eq(&some_addr + 4, gbitmap_get_data_row_info(&bmp, 1).data);
  pbl_test_assert_eq(11, gbitmap_get_data_row_info(&bmp, 3).min_x);
  pbl_test_assert_eq(12, gbitmap_get_data_row_info(&bmp, 3).max_x);
}
