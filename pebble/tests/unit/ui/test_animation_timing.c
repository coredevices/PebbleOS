/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/animation_timing.h>
#include <pebble_asserts.h>

// stubs

// tests

PBL_TEST(animation_timing, scaled) {
  AnimationProgress third = ANIMATION_NORMALIZED_MAX / 3;
  AnimationProgress half = ANIMATION_NORMALIZED_MAX / 2;
  AnimationProgress two_third = ANIMATION_NORMALIZED_MAX * 2 / 3;
  AnimationProgress four_third = ANIMATION_NORMALIZED_MAX * 4 / 3;

  AnimationProgress (*f)(AnimationProgress time_normalized, AnimationProgress interval_start,
                         AnimationProgress interval_end) = animation_timing_scaled;

  pbl_test_assert_eq(-half, f(-half, 0, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(0, f(0, 0, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(third, f(third, 0, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(two_third, f(two_third, 0, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(four_third, f(four_third, 0, ANIMATION_NORMALIZED_MAX));

  pbl_test_assert_eq(-65535, f(-half, 0, half));
  pbl_test_assert_eq(0, f(0, 0, half));
  pbl_test_assert_eq(43690, f(third, 0, half));
  pbl_test_assert_eq(87381, f(two_third, 0, half));
  pbl_test_assert_eq(174762, f(four_third, 0, half));

  pbl_test_assert_eq(-131066, f(-half, half, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(-65533, f(0, half, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(-21843, f(third, half, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(21845, f(two_third, half, ANIMATION_NORMALIZED_MAX));
  pbl_test_assert_eq(109224, f(four_third, half, ANIMATION_NORMALIZED_MAX));
}
