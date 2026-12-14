/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <services/light/als_screen_compensation.h>

// Q8 unity gain and black-scale clamps used throughout.
#define UNITY_Q8     (256u)
#define SCALE_8X_Q8  (8u * 256u)
#define SCALE_32X_Q8 (32u * 256u)

// 8-bit pixel bytes for fully-opaque white / black (argb: a=3).
#define PX_WHITE (0xFFu) // & 0x3F == 0x3F
#define PX_BLACK (0xC0u) // & 0x3F == 0x00

// --- Fakes for the region helper's only external dependencies ---------------
// Real lookup lives in gtypes.c; we only need the white/black entries here so
// the region-averaging logic is exercised without linking the graphics libs.
const GColor8Component g_color_luminance_lookup[64] = {
  [0x00] = 0, // black -> luminance 0
  [0x3F] = 3, // white -> luminance 3 (max)
};

// Mirrors the non-circular branch of the real gbitmap_get_data_row_info().
GBitmapDataRowInfo gbitmap_get_data_row_info(const GBitmap *bitmap, uint16_t y) {
  return (GBitmapDataRowInfo){
    .data = (uint8_t *)bitmap->addr + y * bitmap->row_size_bytes,
    .min_x = 0,
    .max_x = (int16_t)(grect_get_max_x(&bitmap->bounds) - 1),
  };
}

static GBitmap prv_make_bitmap(uint8_t *pixels, int16_t w, int16_t h) {
  GBitmap b = {};
  b.addr = pixels;
  b.row_size_bytes = (uint16_t)w;
  b.info.format = GBitmapFormat8Bit;
  b.bounds = (GRect){.origin = {0, 0}, .size = {w, h}};
  return b;
}

PBL_TEST_SETUP(als_screen_compensation) {
}
PBL_TEST_TEARDOWN(als_screen_compensation) {
}

// --- als_compensation_apply() ----------------------------------------------

#define LEVEL_MAX 65536U

PBL_TEST(als_screen_compensation, apply_white_is_unity) {
  // White (L=1) -> gain 1.0x regardless of black_scale.
  pbl_test_assert_eq(als_compensation_apply(1000, UNITY_Q8, SCALE_8X_Q8, LEVEL_MAX), 1000);
}

PBL_TEST(als_screen_compensation, apply_black_is_full_scale) {
  // Black (L=0) -> gain == black_scale.
  pbl_test_assert_eq(als_compensation_apply(100, 0, SCALE_8X_Q8, LEVEL_MAX), 800);
}

PBL_TEST(als_screen_compensation, apply_inverse_luminance) {
  // Inverse-luminance: gain(L) = 256/lum. Use a large black_scale so the dark
  // clamp doesn't engage. raw 256 -> corrected == gain (256/lum * 256 / 256).
  pbl_test_assert_eq(als_compensation_apply(256, UNITY_Q8 / 2, SCALE_32X_Q8, LEVEL_MAX),
                     512);                                                            // 2.00x
  pbl_test_assert_eq(als_compensation_apply(256, 85, SCALE_32X_Q8, LEVEL_MAX), 771);  // ~3.01x
  pbl_test_assert_eq(als_compensation_apply(256, 170, SCALE_32X_Q8, LEVEL_MAX), 385); // ~1.51x
}

PBL_TEST(als_screen_compensation, apply_clamps_dark_end) {
  // Near-black: 256/10 == 25.6x would exceed the 8x black_scale -> clamp to 8x.
  pbl_test_assert_eq(als_compensation_apply(256, 10, SCALE_8X_Q8, LEVEL_MAX), 256 * 8);
}

PBL_TEST(als_screen_compensation, apply_unity_scale_is_passthrough) {
  // black_scale == 1.0x disables the feature: corrected == raw for any L.
  pbl_test_assert_eq(als_compensation_apply(1234, 0, UNITY_Q8, LEVEL_MAX), 1234);
  pbl_test_assert_eq(als_compensation_apply(1234, UNITY_Q8, UNITY_Q8, LEVEL_MAX), 1234);
  pbl_test_assert_eq(als_compensation_apply(1234, UNITY_Q8 / 2, UNITY_Q8, LEVEL_MAX), 1234);
}

PBL_TEST(als_screen_compensation, apply_zero_raw) {
  pbl_test_assert_eq(als_compensation_apply(0, 0, SCALE_8X_Q8, LEVEL_MAX), 0);
}

PBL_TEST(als_screen_compensation, apply_clamps_to_max) {
  // 20000 * 8 == 160000 > LEVEL_MAX
  pbl_test_assert_eq(als_compensation_apply(20000, 0, SCALE_8X_Q8, LEVEL_MAX), LEVEL_MAX);
}

PBL_TEST(als_screen_compensation, apply_no_overflow) {
  // Largest possible inputs must not overflow the 64-bit intermediate.
  pbl_test_assert_eq(als_compensation_apply(UINT32_MAX, 0, 65535, UINT32_MAX), UINT32_MAX);
}

PBL_TEST(als_screen_compensation, apply_luminance_above_unity_clamped) {
  // avg_luminance_q8 > 256 is clamped to white (unity gain).
  pbl_test_assert_eq(als_compensation_apply(1000, 1000, SCALE_8X_Q8, LEVEL_MAX), 1000);
}

// --- als_compensation_region_luminance() -----------------------------------

PBL_TEST(als_screen_compensation, region_all_white) {
  uint8_t px[4 * 4];
  memset(px, PX_WHITE, sizeof(px));
  GBitmap b = prv_make_bitmap(px, 4, 4);
  pbl_test_assert_eq(als_compensation_region_luminance(&b, 0, 0, 4, 4), 256);
}

PBL_TEST(als_screen_compensation, region_all_black) {
  uint8_t px[4 * 4];
  memset(px, PX_BLACK, sizeof(px));
  GBitmap b = prv_make_bitmap(px, 4, 4);
  pbl_test_assert_eq(als_compensation_region_luminance(&b, 0, 0, 4, 4), 0);
}

PBL_TEST(als_screen_compensation, region_checkerboard) {
  // Half white, half black -> avg 255/0 == 127 (Q8).
  uint8_t px[2 * 2] = {PX_WHITE, PX_BLACK, PX_BLACK, PX_WHITE};
  GBitmap b = prv_make_bitmap(px, 2, 2);
  pbl_test_assert_eq(als_compensation_region_luminance(&b, 0, 0, 2, 2), 127);
}

PBL_TEST(als_screen_compensation, region_clamps_offscreen) {
  // A region extending past the bounds only counts the valid (white) pixels.
  uint8_t px[4 * 4];
  memset(px, PX_WHITE, sizeof(px));
  GBitmap b = prv_make_bitmap(px, 4, 4);
  pbl_test_assert_eq(als_compensation_region_luminance(&b, 2, 2, 10, 10), 256);
}

PBL_TEST(als_screen_compensation, region_empty_is_unity) {
  uint8_t px[4 * 4];
  memset(px, PX_BLACK, sizeof(px));
  GBitmap b = prv_make_bitmap(px, 4, 4);
  // Zero-area region and NULL bitmap both yield unity (256 == no-op gain).
  pbl_test_assert_eq(als_compensation_region_luminance(&b, 0, 0, 0, 4), 256);
  pbl_test_assert_eq(als_compensation_region_luminance(nullptr, 0, 0, 4, 4), 256);
}
