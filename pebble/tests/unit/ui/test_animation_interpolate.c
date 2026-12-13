/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/animation_interpolate.h>

InterpolateInt64Function s_animation_private_current_interpolate_override;

InterpolateInt64Function animation_private_current_interpolate_override(void) {
  return s_animation_private_current_interpolate_override;
}

PBL_TEST_SETUP(animation_interpolate) {
  s_animation_private_current_interpolate_override = nullptr;
}

PBL_TEST(animation_interpolate, override_is_null) {
  pbl_test_assert_eq(-10000, interpolate_int16(0, -10000, 10000));
  pbl_test_assert_eq(10000, interpolate_int16(ANIMATION_NORMALIZED_MAX, -10000, 10000));
}

PBL_TEST(animation_interpolate, gsize) {
  const GSize from = GSize(10, 100);
  const GSize to = GSize(30, 300);
  const int32_t half = ANIMATION_NORMALIZED_MAX / 2;
  const GSize mid = interpolate_gsize(half, from, to);
  pbl_test_assert_eq(interpolate_int16(half, from.w, to.w), mid.w);
  pbl_test_assert_eq(interpolate_int16(half, from.h, to.h), mid.h);
  const GSize end = interpolate_gsize(ANIMATION_NORMALIZED_MAX, from, to);
  pbl_test_assert_eq(30, end.w);
  pbl_test_assert_eq(300, end.h);
}

static AnimationProgress s_override_progress;
static int64_t s_override_from;
static int64_t s_override_to;

int64_t prv_override_capture_args(AnimationProgress p, int64_t a, int64_t b) {
  s_override_progress = p;
  s_override_from = a;
  s_override_to = b;
  return 1;
}

PBL_TEST(animation_interpolate, override_gets_called) {
  s_animation_private_current_interpolate_override = prv_override_capture_args;
  pbl_test_assert_eq(1, interpolate_int16(2, 3, 4));
  pbl_test_assert_eq(2, s_override_progress);
  pbl_test_assert_eq(3, s_override_from);
  pbl_test_assert_eq(4, s_override_to);
}

int64_t prv_override_times_two(AnimationProgress p, int64_t a, int64_t b) {
  return interpolate_int64_linear(p, a, b) * 2;
}

PBL_TEST(animation_interpolate, override_gets_clipped) {
  s_animation_private_current_interpolate_override = prv_override_times_two;

  pbl_test_assert_eq(INT16_MIN, interpolate_int16(0, -20000, 20000));
  pbl_test_assert_eq(INT16_MAX, interpolate_int16(ANIMATION_NORMALIZED_MAX, -20000, 20000));
}

PBL_TEST(animation_interpolate, moook) {
  const int expected[] = {-20000, -19999, -19980, 20004, 20002, 20001, 20000};
  const int num_frames = PBL_ARRAY_SIZE(expected);
  for (int i = 0; i < num_frames; i++) {
    printf("frame: %d\n", i);
    pbl_test_assert_eq(
        interpolate_moook((i * ANIMATION_NORMALIZED_MAX) / num_frames, -20000, 20000), expected[i]);
  }
}

PBL_TEST(animation_interpolate, moook_in) {
  const int expected[] = {-20000, -19999, -19980};
  const int num_frames = PBL_ARRAY_SIZE(expected);
  for (int i = 0; i < num_frames; i++) {
    printf("frame: %d\n", i);
    pbl_test_assert_eq(
        interpolate_moook_in_only((i * ANIMATION_NORMALIZED_MAX) / num_frames, -20000, 20000),
        expected[i]);
  }
  pbl_test_assert_eq(interpolate_moook_in_only(ANIMATION_NORMALIZED_MAX, -20000, 20000), 20000);
}

PBL_TEST(animation_interpolate, moook_out) {
  const int expected[] = {20004, 20002, 20001, 20000};
  const int num_frames = PBL_ARRAY_SIZE(expected);
  for (int i = 0; i < num_frames; i++) {
    printf("frame: %d\n", i);
    pbl_test_assert_eq(
        interpolate_moook_out((i * ANIMATION_NORMALIZED_MAX) / num_frames, -20000, 20000, 0, true),
        expected[i]);
  }
}

PBL_TEST(animation_interpolate, moook_soft) {
  const int32_t moook_num_soft_frames = 3;
  pbl_test_assert_eq(-20000, interpolate_moook_soft(0, -20000, 20000, moook_num_soft_frames));

  // mid frame is closer to end due to more end frames
  pbl_test_assert_eq(6676, interpolate_moook_soft(ANIMATION_NORMALIZED_MAX / 2, -20000, 20000,
                                                  moook_num_soft_frames));

  pbl_test_assert_eq(20000, interpolate_moook_soft(ANIMATION_NORMALIZED_MAX, -20000, 20000,
                                                   moook_num_soft_frames));
}

static const int32_t s_custom_moook_in[] = {0, 2, 8};
static const int32_t s_custom_moook_out[] = {21, 9, 3, 0};
static const MoookConfig s_custom_moook = {
  .frames_in = s_custom_moook_in,
  .num_frames_in = PBL_ARRAY_SIZE(s_custom_moook_in),
  .frames_out = s_custom_moook_out,
  .num_frames_out = PBL_ARRAY_SIZE(s_custom_moook_out),
  .num_frames_mid = 3,
};

PBL_TEST(animation_interpolate, moook_custom) {
  pbl_test_assert_eq(330, interpolate_moook_custom_duration(&s_custom_moook));

  pbl_test_assert_eq(-20000, interpolate_moook_custom(0, -20000, 20000, &s_custom_moook));

  // mid frame is closer to end due to more end frames
  pbl_test_assert_eq(
      6683, interpolate_moook_custom(ANIMATION_NORMALIZED_MAX / 2, -20000, 20000, &s_custom_moook));

  pbl_test_assert_eq(
      20000, interpolate_moook_custom(ANIMATION_NORMALIZED_MAX, -20000, 20000, &s_custom_moook));
}
