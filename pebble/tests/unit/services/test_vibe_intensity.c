/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/services/vibes/vibe_intensity.h>

// Stubs
/////////

// Setup and Teardown
//////////////////////

PBL_TEST_SETUP(vibe_intensity) {
}

PBL_TEST_TEARDOWN(vibe_intensity) {
}

// Tests
/////////

PBL_TEST(vibe_intensity, strength_for_intensity) {
  pbl_test_assert_eq(get_strength_for_intensity(VibeIntensityLow), 40);
  pbl_test_assert_eq(get_strength_for_intensity(VibeIntensityMedium), 67);
  pbl_test_assert_eq(get_strength_for_intensity(VibeIntensityHigh), 100);
}

PBL_TEST(vibe_intensity, get_string_for_intensity) {
  // A bogus intensity returns NULL
  pbl_test_assert_ptr_eq(vibe_intensity_get_string_for_intensity(VibeIntensityNum), nullptr);

  pbl_test_assert_str_eq(vibe_intensity_get_string_for_intensity(VibeIntensityLow),
                         "Standard - Low");
  pbl_test_assert_str_eq(vibe_intensity_get_string_for_intensity(VibeIntensityMedium),
                         "Standard - Medium");
  pbl_test_assert_str_eq(vibe_intensity_get_string_for_intensity(VibeIntensityHigh),
                         "Standard - High");
}

PBL_TEST(vibe_intensity, cycle_next) {
  // Low -> Medium
  pbl_test_assert(vibe_intensity_cycle_next(VibeIntensityLow) == VibeIntensityMedium);

  // Medium -> High
  pbl_test_assert(vibe_intensity_cycle_next(VibeIntensityMedium) == VibeIntensityHigh);

  // High -> Low
  pbl_test_assert(vibe_intensity_cycle_next(VibeIntensityHigh) == VibeIntensityLow);
}
