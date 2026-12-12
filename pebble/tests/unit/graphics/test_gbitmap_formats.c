/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>

// stubs

/////////////////////////////

PBL_TEST(gbitmap_formats, create_blank) {
  pbl_test_assert(offsetof(GBitmap, palette) == offsetof(GBitmap, data_row_infos)); // union

#ifdef CONFIG_PLATFORM_GABBRO
  GBitmap *bmp;
  const GSize s10 = GSize(10, 10);
  const GSize s_full = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);

  bmp = gbitmap_create_blank(s10, GBitmapFormat1Bit);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(nullptr == bmp->data_row_infos);

  bmp = gbitmap_create_blank(s10, GBitmapFormat8Bit);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(nullptr == bmp->data_row_infos);

  bmp = gbitmap_create_blank(s10, GBitmapFormat1BitPalette);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(nullptr != bmp->palette);

  bmp = gbitmap_create_blank(s10, GBitmapFormat2BitPalette);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(nullptr != bmp->palette);

  bmp = gbitmap_create_blank(s10, GBitmapFormat4BitPalette);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(nullptr != bmp->palette);

  bmp = gbitmap_create_blank(s10, GBitmapFormat8BitCircular);
  pbl_test_assert(nullptr == bmp);

  bmp = gbitmap_create_blank(s_full, GBitmapFormat8BitCircular);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(nullptr == bmp->data_row_infos);
  GBitmapDataRowInfo info = gbitmap_get_data_row_info(bmp, 0);
  pbl_test_assert_ptr_eq(bmp->addr, info.data);
  pbl_test_assert_eq(113, info.min_x);
  pbl_test_assert_eq(146, info.max_x);
  info = gbitmap_get_data_row_info(bmp, PBL_DISPLAY_HEIGHT / 2);
  pbl_test_assert_ptr_eq((uint8_t *)bmp->addr + PBL_DISPLAY_HEIGHT / 2 * PBL_DISPLAY_WIDTH,
                         info.data);
  pbl_test_assert_eq(0, info.min_x);
  pbl_test_assert_eq(PBL_DISPLAY_WIDTH - 1, info.max_x);
  info = gbitmap_get_data_row_info(bmp, PBL_DISPLAY_HEIGHT - 1);
  pbl_test_assert_eq(113, info.min_x);
  pbl_test_assert_eq(146, info.max_x);
#endif
}

PBL_TEST(gbitmap_formats, create_blank_with_palette) {
#ifdef CONFIG_PLATFORM_GABBRO
  const GSize s10 = GSize(10, 10);
  const GSize s_full = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  GBitmap *bmp;
  GColor8 *p = (GColor8 *)&p; // some value to test against

  pbl_test_assert(nullptr == gbitmap_create_blank_with_palette(s10, GBitmapFormat1Bit, p, true));
  pbl_test_assert(nullptr == gbitmap_create_blank_with_palette(s10, GBitmapFormat8Bit, p, true));

  bmp = gbitmap_create_blank_with_palette(s10, GBitmapFormat1BitPalette, p, true);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(p == gbitmap_get_palette(bmp));

  bmp = gbitmap_create_blank_with_palette(s10, GBitmapFormat2BitPalette, p, true);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(p == gbitmap_get_palette(bmp));

  bmp = gbitmap_create_blank_with_palette(s10, GBitmapFormat4BitPalette, p, true);
  pbl_test_assert(nullptr != bmp);
  pbl_test_assert(p == gbitmap_get_palette(bmp));

  pbl_test_assert(nullptr ==
                  gbitmap_create_blank_with_palette(s10, GBitmapFormat8BitCircular, p, true));
  pbl_test_assert(nullptr ==
                  gbitmap_create_blank_with_palette(s_full, GBitmapFormat8BitCircular, p, true));
#endif
}

PBL_TEST(gbitmap_formats, display_framebuffer_bytes) {
#ifdef CONFIG_PLATFORM_FLINT
  const size_t expected = 20 * 168; // 20 * 8 == 144px + 2 bytes padding per scanline
#endif
#ifdef CONFIG_PLATFORM_EMERY
  const size_t expected = 200 * 228;
#endif
#ifdef CONFIG_PLATFORM_GABBRO
  const size_t expected = 260 * 260;
#endif
  pbl_test_assert_eq(expected, DISPLAY_FRAMEBUFFER_BYTES);
}

size_t prv_gbitmap_size_for_data(GSize size, GBitmapFormat format);

PBL_TEST(gbitmap_formats, size_for_data) {
  pbl_test_assert_eq(40, prv_gbitmap_size_for_data(GSize(13, 10), GBitmapFormat1Bit));
  pbl_test_assert_eq(130, prv_gbitmap_size_for_data(GSize(13, 10), GBitmapFormat8Bit));
  pbl_test_assert_eq(20, prv_gbitmap_size_for_data(GSize(13, 10), GBitmapFormat1BitPalette));
  pbl_test_assert_eq(40, prv_gbitmap_size_for_data(GSize(13, 10), GBitmapFormat2BitPalette));
  pbl_test_assert_eq(70, prv_gbitmap_size_for_data(GSize(13, 10), GBitmapFormat4BitPalette));
  pbl_test_assert_eq(0, prv_gbitmap_size_for_data(GSize(13, 10), GBitmapFormat8BitCircular));

  const size_t expected = PBL_IF_RECT_ELSE(0, DISPLAY_FRAMEBUFFER_BYTES);
  pbl_test_assert_eq(expected,
                     prv_gbitmap_size_for_data(GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT),
                                               GBitmapFormat8BitCircular));
}
