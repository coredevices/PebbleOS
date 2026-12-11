/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/size.h>

#include <applib/graphics/gdraw_command_private.h>
#include <applib/graphics/graphics_circle.h>
#include <applib/ui/animation.h>
#include <fake_pbl_std.h>
#include <fake_rtc.h>
#include <fff.h>
#include <pbl_test.h>

// Included last: pebble_compat.h remaps libc names with function-like macros.
#include <apps/system/weather/weather_math.h>
#undef time
#undef localtime

#define FB_W 8
#define FB_H 6

static GBitmap s_fb;
static uint8_t s_fb_data[FB_W * FB_H];
static bool s_fb_available;
static bool s_dark_mode;

GBitmap *graphics_capture_frame_buffer(GContext *ctx) {
  return s_fb_available ? &s_fb : NULL;
}

bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  return true;
}

bool system_theme_is_dark_mode(void) {
  return s_dark_mode;
}

GColor system_theme_get_bg_color(void) {
  return s_dark_mode ? GColorBlack : GColorWhite;
}

GColor system_theme_get_fg_color(void) {
  return s_dark_mode ? GColorWhite : GColorBlack;
}

void graphics_context_move_draw_box(GContext *ctx, GPoint offset) {
}

FAKE_VOID_FUNC(graphics_fill_radial, GContext *, GRect, GOvalScaleMode, uint16_t, int32_t, int32_t);
FAKE_VOID_FUNC(graphics_fill_circle, GContext *, GPoint, uint16_t);
FAKE_VOID_FUNC(graphics_context_set_fill_color, GContext *, GColor);

#define FAKES(FAKE) \
  FAKE(graphics_fill_radial) FAKE(graphics_fill_circle) FAKE(graphics_context_set_fill_color)

static void prv_init_fb(void) {
  s_fb = (GBitmap){
    .addr = s_fb_data,
    .row_size_bytes = FB_W,
    .info.format = GBitmapFormat8Bit,
    .info.version = GBITMAP_VERSION_CURRENT,
    .bounds = GRect(0, 0, FB_W, FB_H),
  };
  for (int i = 0; i < FB_W * FB_H; i++) {
    s_fb_data[i] = (uint8_t)(0xC0 | (i / FB_W + 1));
  }
}

PBL_TEST_SETUP(weather_math) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  s_dark_mode = false;
  s_fb_available = true;
  prv_init_fb();
  // Thursday 2015-01-01 12:00:00 UTC
  fake_rtc_init(0, 1420113600);
  time_util_update_timezone(&(TimezoneInfo){.tm_zone = "UTC"}, 0, 0);
}

PBL_TEST(weather_math, scale_u32) {
  pbl_test_assert_eq(weather_scale_u32(100, 3, 4), 75);
  pbl_test_assert_eq(weather_scale_u32(7, 1, 2), 3);
  pbl_test_assert_eq(weather_scale_u32(5, 7, 0), 0);
  // whole/remainder split keeps large values from overflowing
  pbl_test_assert_eq(weather_scale_u32(4000000000u, 1, 2), 2000000000u);
  pbl_test_assert_eq(weather_scale_u32(3000000000u, 2, 3), 2000000000u);
}

PBL_TEST(weather_math, scale_i32) {
  pbl_test_assert_eq(weather_scale_i32(100, 3, 4), 75);
  pbl_test_assert_eq(weather_scale_i32(-100, 3, 4), -75);
  pbl_test_assert_eq(weather_scale_i32(100, -3, 4), -75);
  pbl_test_assert_eq(weather_scale_i32(100, 3, -4), -75);
  pbl_test_assert_eq(weather_scale_i32(-100, -3, 4), 75);
  pbl_test_assert_eq(weather_scale_i32(-100, -3, -4), -75);
  pbl_test_assert_eq(weather_scale_i32(10, 1, 0), 0);
  pbl_test_assert_eq(weather_scale_i32(0, 5, 3), 0);
}

PBL_TEST(weather_math, isqrt) {
  pbl_test_assert_eq(weather_isqrt(-5), 0);
  pbl_test_assert_eq(weather_isqrt(0), 0);
  pbl_test_assert_eq(weather_isqrt(1), 1);
  pbl_test_assert_eq(weather_isqrt(3), 1);
  pbl_test_assert_eq(weather_isqrt(4), 2);
  pbl_test_assert_eq(weather_isqrt(99), 9);
  pbl_test_assert_eq(weather_isqrt(100), 10);
  pbl_test_assert_eq(weather_isqrt(INT32_MAX), 46340);
  for (int32_t v = 1; v < 5000; v += 7) {
    const int32_t r = weather_isqrt(v);
    pbl_test_assert_le(r * r, v);
    pbl_test_assert_gt((r + 1) * (r + 1), v);
  }
}

PBL_TEST(weather_math, norm_square) {
  const int32_t max = ANIMATION_NORMALIZED_MAX;
  pbl_test_assert_eq(weather_norm_square(-1), 0);
  pbl_test_assert_eq(weather_norm_square(0), 0);
  pbl_test_assert_eq(weather_norm_square(max), max);
  pbl_test_assert_eq(weather_norm_square(max + 100), max);
  pbl_test_assert_eq(weather_norm_square(max / 2), max / 4);
}

PBL_TEST(weather_math, norm_bell) {
  const int32_t max = ANIMATION_NORMALIZED_MAX;
  pbl_test_assert_eq(weather_norm_bell(0), 0);
  pbl_test_assert_eq(weather_norm_bell(-3), 0);
  pbl_test_assert_eq(weather_norm_bell(max), 0);
  pbl_test_assert_eq(weather_norm_bell(max + 1), 0);
  // peaks at the middle
  pbl_test_assert_near(weather_norm_bell(max / 2), max, 1);
  pbl_test_assert_lt(weather_norm_bell(max / 4), weather_norm_bell(max / 2));
  pbl_test_assert_eq(weather_norm_bell(max / 4), weather_norm_bell(max - max / 4));
}

PBL_TEST(weather_math, interpolate_moook_soft1) {
  pbl_test_assert_eq(weather_interpolate_moook_soft1(0, 10, 50), 10);
  pbl_test_assert_eq(weather_interpolate_moook_soft1(ANIMATION_NORMALIZED_MAX, 10, 50), 50);
  pbl_test_assert_eq(weather_interpolate_moook_soft1(ANIMATION_NORMALIZED_MAX / 2, 10, 50),
                     interpolate_moook_soft(ANIMATION_NORMALIZED_MAX / 2, 10, 50, 1));
}

PBL_TEST(weather_math, uv_severity_color) {
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(0), GColorIslamicGreen));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(2), GColorIslamicGreen));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(3), GColorChromeYellow));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(5), GColorChromeYellow));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(6), GColorOrange));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(7), GColorOrange));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(8), GColorRed));
  pbl_test_assert(gcolor_equal(weather_uv_severity_color(11), GColorRed));
}

PBL_TEST(weather_math, diurnal_curve) {
  pbl_test_assert_eq(weather_diurnal_curve[15], 100);
  for (size_t i = 0; i < PBL_ARRAY_SIZE(weather_diurnal_curve); i++) {
    pbl_test_assert_le(weather_diurnal_curve[i], 100);
  }
}

PBL_TEST(weather_math, copy_text) {
  char buf[6];

  memset(buf, 'x', sizeof(buf));
  weather_copy_text(buf, sizeof(buf), "abc");
  pbl_test_assert_str_eq(buf, "abc");

  weather_copy_text(buf, sizeof(buf), NULL);
  pbl_test_assert_str_eq(buf, "");

  weather_copy_text(buf, sizeof(buf), "abcdefgh");
  pbl_test_assert_str_eq(buf, "abcde");

  weather_copy_text(buf, sizeof(buf), "abcde");
  pbl_test_assert_str_eq(buf, "abcde");

  // "ab" then U+00E9 (2 bytes) then U+20AC (3 bytes): the euro sign does not fit
  weather_copy_text(buf, sizeof(buf), "ab\xC3\xA9\xE2\x82\xAC");
  pbl_test_assert_str_eq(buf, "ab\xC3\xA9");

  // the cut lands inside the 2-byte character
  weather_copy_text(buf, sizeof(buf), "abcd\xC3\xA9");
  pbl_test_assert_str_eq(buf, "abcd");

  buf[0] = 'q';
  weather_copy_text(buf, 0, "abc");
  pbl_test_assert_eq(buf[0], 'q');

  char one[1];
  weather_copy_text(one, sizeof(one), "abc");
  pbl_test_assert_str_eq(one, "");
}

PBL_TEST(weather_math, fill_weekday_abbrev) {
  char buf[8];

  weather_fill_weekday_abbrev(0, "xyz", buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "THU");
  weather_fill_weekday_abbrev(1, NULL, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "FRI");
  weather_fill_weekday_abbrev(-1, NULL, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "WED");
  weather_fill_weekday_abbrev(3, NULL, buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "SUN");

  // strftime has no room: the fallback is used, upper-cased and cut to 3 chars
  char small[1];
  weather_fill_weekday_abbrev(0, "mon", small, sizeof(small));
  pbl_test_assert_str_eq(small, "");

  char two[2];
  weather_fill_weekday_abbrev(0, "monday", two, sizeof(two));
  pbl_test_assert_str_eq(two, "M");
  weather_fill_weekday_abbrev(0, NULL, two, sizeof(two));
  pbl_test_assert_str_eq(two, "-");
  weather_fill_weekday_abbrev(0, "", two, sizeof(two));
  pbl_test_assert_str_eq(two, "-");

  // no buffer: nothing happens
  weather_fill_weekday_abbrev(0, "mon", NULL, 4);
  buf[0] = 'z';
  weather_fill_weekday_abbrev(0, "mon", buf, 0);
  pbl_test_assert_eq(buf[0], 'z');
}

PBL_TEST(weather_math, same_local_hour) {
  const time_t hour = 1420113600; // 12:00:00 UTC
  pbl_test_assert(weather_same_local_hour(hour + 30 * 60, hour));
  pbl_test_assert(weather_same_local_hour(hour + 59 * 60 + 59, hour));
  pbl_test_assert(weather_same_local_hour(hour + 10, hour + 10));
  // previous hour, less than an hour ago
  pbl_test_assert(!weather_same_local_hour(hour + 10, hour - 10));
  // an hour or more ago
  pbl_test_assert(!weather_same_local_hour(hour + 3600, hour));
  // in the future
  pbl_test_assert(!weather_same_local_hour(hour, hour + 1));
  // unset
  pbl_test_assert(!weather_same_local_hour(hour, 0));
  pbl_test_assert(!weather_same_local_hour(hour, -5));
}

PBL_TEST(weather_math, store_hourly_precip) {
  uint8_t hours[WEATHER_PRECIP_HOURS];
  uint8_t precip[WEATHER_PRECIP_HOURS + 4];
  for (size_t i = 0; i < PBL_ARRAY_SIZE(precip); i++) {
    precip[i] = (uint8_t)(i * 2);
  }

  // too short a series: nothing stored
  memset(hours, 0, sizeof(hours));
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, 23), 0);
  for (size_t i = 0; i < WEATHER_PRECIP_HOURS; i++) {
    pbl_test_assert_eq(hours[i], WEATHER_PRECIP_UNKNOWN);
  }

  // today only: tomorrow is unknown
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, 30), 24);
  pbl_test_assert_eq(hours[0], 0);
  pbl_test_assert_eq(hours[23], 46);
  pbl_test_assert_eq(hours[24], WEATHER_PRECIP_UNKNOWN);
  pbl_test_assert_eq(hours[47], WEATHER_PRECIP_UNKNOWN);

  // both days, extra hours ignored, values over 100 unknown
  precip[5] = 101;
  precip[6] = 100;
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, PBL_ARRAY_SIZE(precip)),
                     WEATHER_PRECIP_HOURS);
  pbl_test_assert_eq(hours[5], WEATHER_PRECIP_UNKNOWN);
  pbl_test_assert_eq(hours[6], 100);
  pbl_test_assert_eq(hours[47], 94);

  // no known hour
  memset(precip, 200, sizeof(precip));
  pbl_test_assert_eq(weather_store_hourly_precip(hours, precip, WEATHER_PRECIP_HOURS), 0);
  pbl_test_assert_eq(hours[0], WEATHER_PRECIP_UNKNOWN);
}

PBL_TEST(weather_math, capture_framebuffer_rect) {
  uint8_t dst_data[4 * 3];
  GBitmap dst = {
    .addr = dst_data,
    .row_size_bytes = 4,
    .info.format = GBitmapFormat8Bit,
    .info.version = GBITMAP_VERSION_CURRENT,
    .bounds = GRect(0, 0, 4, 3),
  };
  memset(dst_data, 0, sizeof(dst_data));

  // 3x2 region at (6, 1): its right column falls off the framebuffer
  weather_capture_framebuffer_rect(&s_fb, &dst, GRect(6, 1, 3, 2), 1);
  const uint8_t bg = GColorWhite.argb;
  for (int row = 0; row < 2; row++) {
    const uint8_t src = (uint8_t)(0xC0 | (row + 2));
    pbl_test_assert_eq(dst_data[row * 4 + 0], 0);
    pbl_test_assert_eq(dst_data[row * 4 + 1], src);
    pbl_test_assert_eq(dst_data[row * 4 + 2], src);
    pbl_test_assert_eq(dst_data[row * 4 + 3], bg);
    // the captured pixels are cleared from the framebuffer
    pbl_test_assert_eq(s_fb_data[(row + 1) * FB_W + 5], src);
    pbl_test_assert_eq(s_fb_data[(row + 1) * FB_W + 6], bg);
    pbl_test_assert_eq(s_fb_data[(row + 1) * FB_W + 7], bg);
  }
  pbl_test_assert_eq(dst_data[8], 0);

  // entirely off to the right: only the background is written
  s_dark_mode = true;
  memset(dst_data, 0, sizeof(dst_data));
  weather_capture_framebuffer_rect(&s_fb, &dst, GRect(FB_W + 2, 0, 2, 1), 0);
  pbl_test_assert_eq(dst_data[0], GColorBlack.argb);
  pbl_test_assert_eq(dst_data[1], GColorBlack.argb);
  pbl_test_assert_eq(dst_data[2], 0);
}

static int prv_count(uint8_t value) {
  int n = 0;
  for (int i = 0; i < FB_W * FB_H; i++) {
    n += (s_fb_data[i] == value);
  }
  return n;
}

static void prv_check_rows_from_source(void) {
  // every row is either background or a whole row of the snapshot
  const uint8_t bg = system_theme_get_bg_color().argb;
  for (int y = 0; y < FB_H; y++) {
    const uint8_t first = s_fb_data[y * FB_W];
    pbl_test_assert(first == bg || (first >= 0xC1 && first <= 0xC0 + FB_H));
    for (int x = 1; x < FB_W; x++) {
      pbl_test_assert_eq(s_fb_data[y * FB_W + x], first);
    }
  }
}

PBL_TEST(weather_math, render_squash_vertical_modes) {
  static const int modes[] = {
    WEATHER_SQUASH_DROP_IN,    WEATHER_SQUASH_DOWN_EXIT, WEATHER_SQUASH_RISE_IN,
    WEATHER_SQUASH_CLOCK_EXIT, WEATHER_SQUASH_UP_EXIT,
  };
  uint8_t scratch[FB_W * FB_H];
  const uint8_t bg = GColorWhite.argb;

  for (size_t i = 0; i < PBL_ARRAY_SIZE(modes); i++) {
    // entrances finish fully in place
    const bool entrance = modes[i] == WEATHER_SQUASH_DROP_IN || modes[i] == WEATHER_SQUASH_RISE_IN;
    prv_init_fb();
    weather_render_squash(NULL, scratch, ANIMATION_NORMALIZED_MAX, modes[i]);
    prv_check_rows_from_source();
    if (entrance) {
      for (int y = 0; y < FB_H; y++) {
        pbl_test_assert_eq(s_fb_data[y * FB_W], 0xC0 | (y + 1));
      }
    } else {
      pbl_test_assert_eq(prv_count(bg), FB_W * FB_H);
    }

    // at the start an exit is still in place, an entrance not yet shown
    prv_init_fb();
    weather_render_squash(NULL, scratch, 0, modes[i]);
    prv_check_rows_from_source();
    if (entrance) {
      pbl_test_assert_eq(prv_count(bg), FB_W * FB_H);
    } else {
      for (int y = 0; y < FB_H; y++) {
        pbl_test_assert_eq(s_fb_data[y * FB_W], 0xC0 | (y + 1));
      }
    }

    // mid-way, from the snapshot of the first call
    prv_init_fb();
    weather_render_squash(NULL, scratch, ANIMATION_NORMALIZED_MAX / 2, modes[i]);
    prv_check_rows_from_source();
    memset(s_fb_data, 0, sizeof(s_fb_data));
    weather_render_squash_cached(NULL, scratch, ANIMATION_NORMALIZED_MAX / 2, modes[i]);
    prv_check_rows_from_source();
  }
}

PBL_TEST(weather_math, render_squash_left_exit) {
  uint8_t scratch[FB_W * FB_H];
  const uint8_t bg = GColorWhite.argb;

  weather_render_squash(NULL, scratch, 0, WEATHER_SQUASH_LEFT_EXIT);
  for (int i = 0; i < FB_W * FB_H; i++) {
    pbl_test_assert_eq(s_fb_data[i], 0xC0 | (i / FB_W + 1));
  }

  prv_init_fb();
  weather_render_squash(NULL, scratch, ANIMATION_NORMALIZED_MAX / 2, WEATHER_SQUASH_LEFT_EXIT);
  for (int y = 0; y < FB_H; y++) {
    for (int x = 0; x < FB_W; x++) {
      const uint8_t px = s_fb_data[y * FB_W + x];
      pbl_test_assert(px == bg || px == (0xC0 | (y + 1)));
    }
  }

  prv_init_fb();
  weather_render_squash(NULL, scratch, ANIMATION_NORMALIZED_MAX, WEATHER_SQUASH_LEFT_EXIT);
  pbl_test_assert_eq(prv_count(bg), FB_W * FB_H);
}

PBL_TEST(weather_math, render_squash_without_framebuffer) {
  uint8_t scratch[FB_W * FB_H];
  memset(scratch, 0xAA, sizeof(scratch));
  s_fb_available = false;
  weather_render_squash(NULL, scratch, 0, WEATHER_SQUASH_DROP_IN);
  weather_render_squash_cached(NULL, scratch, 0, WEATHER_SQUASH_DROP_IN);
  pbl_test_assert_eq(scratch[0], 0xAA);
  pbl_test_assert_eq(s_fb_data[0], 0xC1);
}

PBL_TEST(weather_math, lava_ring_idle) {
  const GPoint center = GPoint(50, 60);
  weather_draw_lava_ring(NULL, center, 20, GColorRed, 1000, true, 0);
  pbl_test_assert_eq(graphics_fill_radial_fake.call_count, 2);
  pbl_test_assert_eq(graphics_fill_circle_fake.call_count, 0);
  pbl_test_assert(grect_equal(&graphics_fill_radial_fake.arg1_history[0], &GRect(30, 40, 40, 40)));
  pbl_test_assert_eq(graphics_fill_radial_fake.arg3_history[0], 2);
  // both arcs start at the phase and span half a turn
  for (int i = 0; i < 2; i++) {
    pbl_test_assert_eq(graphics_fill_radial_fake.arg4_history[i], 1000);
    pbl_test_assert_eq(graphics_fill_radial_fake.arg5_history[i], 1000 + TRIG_MAX_ANGLE / 2);
  }
  pbl_test_assert(gcolor_equal(graphics_context_set_fill_color_fake.arg1_val, GColorRed));
}

PBL_TEST(weather_math, lava_ring_active) {
  const int32_t phase = TRIG_MAX_ANGLE / 4;
  weather_draw_lava_ring(NULL, GPoint(0, 0), 10, GColorBlue, phase, false, 0);
  // the mirrored arc starts at -phase and wraps past a full turn
  pbl_test_assert_eq(graphics_fill_radial_fake.call_count, 3);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg4_history[0], phase);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg5_history[0], phase + TRIG_MAX_ANGLE / 2);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg4_history[1], TRIG_MAX_ANGLE - phase);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg5_history[1], TRIG_MAX_ANGLE);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg4_history[2], 0);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg5_history[2], TRIG_MAX_ANGLE / 4);
  // two sparks and three beads
  pbl_test_assert_eq(graphics_fill_circle_fake.call_count, 5);
  pbl_test_assert_eq(graphics_fill_circle_fake.arg2_history[0], 2);
  pbl_test_assert_eq(graphics_fill_circle_fake.arg2_history[2], 1);
  // the first spark is at the phase: a quarter turn is due east
  pbl_test_assert_eq(graphics_fill_circle_fake.arg1_history[0].x, 10);
  pbl_test_assert_eq(graphics_fill_circle_fake.arg1_history[0].y, 0);
  pbl_test_assert_eq(graphics_fill_circle_fake.arg1_history[1].x, -10);
  pbl_test_assert(gcolor_equal(graphics_context_set_fill_color_fake.arg1_history[1], GColorWhite));
}

PBL_TEST(weather_math, lava_ring_closed) {
  weather_draw_lava_ring(NULL, GPoint(0, 0), 10, GColorBlue, 0, true, TRIG_MAX_ANGLE / 2);
  pbl_test_assert_eq(graphics_fill_radial_fake.call_count, 2);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg4_history[0], 0);
  pbl_test_assert_eq(graphics_fill_radial_fake.arg5_history[0], TRIG_MAX_ANGLE);
}

PBL_TEST(weather_math, recolor_gbitmap) {
  GColor pal[4] = {GColorBlack, GColorDarkGray, GColorLightGray, GColorClear};
  GBitmap bmp = {
    .info.format = GBitmapFormat2BitPalette,
    .info.version = GBITMAP_VERSION_CURRENT,
    .palette = pal,
  };

  // light mode, or no bitmap: unchanged
  weather_recolor_gbitmap_for_dark_mode(&bmp);
  weather_recolor_gbitmap_for_dark_mode(NULL);
  pbl_test_assert(gcolor_equal(pal[0], GColorBlack));

  s_dark_mode = true;
  weather_recolor_gbitmap_for_dark_mode(&bmp);
  pbl_test_assert(gcolor_equal(pal[0], GColorWhite));
  pbl_test_assert(gcolor_equal(pal[1], GColorWhite));
  pbl_test_assert(gcolor_equal(pal[2], GColorBlack));
  pbl_test_assert_eq(pal[3].argb, GColorClear.argb);

  GColor pal1[2] = {GColorWhite, GColorBlack};
  bmp.info.format = GBitmapFormat1BitPalette;
  bmp.palette = pal1;
  weather_recolor_gbitmap_for_dark_mode(&bmp);
  pbl_test_assert(gcolor_equal(pal1[0], GColorBlack));
  pbl_test_assert(gcolor_equal(pal1[1], GColorWhite));

  GColor pal4[16];
  for (int i = 0; i < 16; i++) {
    pal4[i] = GColorWhite;
  }
  bmp.info.format = GBitmapFormat4BitPalette;
  bmp.palette = pal4;
  weather_recolor_gbitmap_for_dark_mode(&bmp);
  pbl_test_assert(gcolor_equal(pal4[15], GColorBlack));

  // not palettized, or palette missing: unchanged
  pal1[0] = GColorBlack;
  bmp.info.format = GBitmapFormat8Bit;
  bmp.palette = pal1;
  weather_recolor_gbitmap_for_dark_mode(&bmp);
  pbl_test_assert(gcolor_equal(pal1[0], GColorBlack));
  bmp.info.format = GBitmapFormat1BitPalette;
  bmp.palette = NULL;
  weather_recolor_gbitmap_for_dark_mode(&bmp);
}

#define NUM_COMMANDS 3
#define CMD_SIZE     sizeof(GDrawCommand)

static void prv_init_commands(GDrawCommandList *list) {
  static const GColor stroke[NUM_COMMANDS] = {
    {GColorBlackARGB8},
    {GColorWhiteARGB8},
    {GColorRedARGB8}
  };
  static const GColor fill[NUM_COMMANDS] = {
    {GColorWhiteARGB8},
    {GColorBlackARGB8},
    {GColorBlueARGB8}
  };
  list->num_commands = NUM_COMMANDS;
  for (int i = 0; i < NUM_COMMANDS; i++) {
    GDrawCommand *cmd = (GDrawCommand *)((uint8_t *)list->commands + i * CMD_SIZE);
    memset(cmd, 0, CMD_SIZE);
    cmd->type = GDrawCommandTypePath;
    cmd->stroke_color = stroke[i];
    cmd->fill_color = fill[i];
  }
}

static void prv_check_inverted(GDrawCommandList *list, bool inverted) {
  GDrawCommand *c0 = gdraw_command_list_get_command(list, 0);
  GDrawCommand *c1 = gdraw_command_list_get_command(list, 1);
  GDrawCommand *c2 = gdraw_command_list_get_command(list, 2);
  pbl_test_assert(gcolor_equal(c0->stroke_color, inverted ? GColorWhite : GColorBlack));
  pbl_test_assert(gcolor_equal(c0->fill_color, inverted ? GColorBlack : GColorWhite));
  pbl_test_assert(gcolor_equal(c1->stroke_color, inverted ? GColorBlack : GColorWhite));
  pbl_test_assert(gcolor_equal(c1->fill_color, inverted ? GColorWhite : GColorBlack));
  // other colors are kept
  pbl_test_assert(gcolor_equal(c2->stroke_color, GColorRed));
  pbl_test_assert(gcolor_equal(c2->fill_color, GColorBlue));
}

PBL_TEST(weather_math, recolor_pdc_image) {
  static uint8_t buf[sizeof(GDrawCommandImage) + NUM_COMMANDS * CMD_SIZE];
  GDrawCommandImage *image = (GDrawCommandImage *)buf;
  memset(buf, 0, sizeof(buf));
  image->version = GDRAW_COMMAND_VERSION;
  prv_init_commands(&image->command_list);

  weather_recolor_pdc_image_for_dark_mode(image);
  prv_check_inverted(&image->command_list, false);

  s_dark_mode = true;
  weather_recolor_pdc_image_for_dark_mode(image);
  prv_check_inverted(&image->command_list, true);

  // inverting twice restores the colors
  weather_invert_pdc_image(image);
  prv_check_inverted(&image->command_list, false);

  weather_invert_pdc_image(NULL);
}

PBL_TEST(weather_math, recolor_pdc_sequence) {
  const size_t frame_size = sizeof(GDrawCommandFrame) + NUM_COMMANDS * CMD_SIZE;
  static uint8_t
      buf[sizeof(GDrawCommandSequence) + 2 * (sizeof(GDrawCommandFrame) + NUM_COMMANDS * CMD_SIZE)];
  GDrawCommandSequence *seq = (GDrawCommandSequence *)buf;
  memset(buf, 0, sizeof(buf));
  seq->version = GDRAW_COMMAND_VERSION;
  seq->num_frames = 2;
  GDrawCommandFrame *frames[2];
  for (int i = 0; i < 2; i++) {
    frames[i] = (GDrawCommandFrame *)((uint8_t *)seq->frames + i * frame_size);
    frames[i]->duration = 10;
    prv_init_commands(&frames[i]->command_list);
  }

  weather_recolor_pdc_sequence_for_dark_mode(seq);
  prv_check_inverted(&frames[0]->command_list, false);

  s_dark_mode = true;
  weather_recolor_pdc_sequence_for_dark_mode(seq);
  prv_check_inverted(&frames[0]->command_list, true);
  prv_check_inverted(&frames[1]->command_list, true);

  weather_invert_pdc_sequence(seq);
  prv_check_inverted(&frames[1]->command_list, false);

  weather_invert_pdc_sequence(NULL);
}
