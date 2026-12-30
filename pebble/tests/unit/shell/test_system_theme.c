/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/platform.h>
#include <pebble/applib/preferred_content_size.h>

// Stubs
///////////////

// Tests
///////////////

PreferredContentSize prv_convert_content_size_between_platforms(PreferredContentSize size,
                                                                PlatformType from_platform,
                                                                PlatformType to_platform);

PBL_TEST(system_theme, convert_content_size_between_platforms) {
  // Converting between the same platform should be return the input
  pbl_test_assert_eq(prv_convert_content_size_between_platforms(
                         PreferredContentSizeMedium, PlatformTypeBasalt, PlatformTypeBasalt),
                     PreferredContentSizeMedium);

  // Converting between two platforms with the same default content size should return the input
  pbl_test_assert_eq(prv_convert_content_size_between_platforms(
                         PreferredContentSizeMedium, PlatformTypeDiorite, PlatformTypeBasalt),
                     PreferredContentSizeMedium);

  // Passing in an invalid from_platform or to_platform should assert
  pbl_test_assert_panic(prv_convert_content_size_between_platforms(
      PreferredContentSizeSmall, PlatformTypeGabbro + 1, PlatformTypeBasalt));
  pbl_test_assert_panic(prv_convert_content_size_between_platforms(
      PreferredContentSizeSmall, PlatformTypeBasalt, PlatformTypeGabbro + 1));

  // Converting from Emery to Basalt should return one size smaller
  pbl_test_assert_eq(prv_convert_content_size_between_platforms(
                         PreferredContentSizeLarge, PlatformTypeEmery, PlatformTypeBasalt),
                     PreferredContentSizeMedium);

  // Converting from Aplite to Emery should return one size larger
  pbl_test_assert_eq(prv_convert_content_size_between_platforms(
                         PreferredContentSizeLarge, PlatformTypeAplite, PlatformTypeEmery),
                     PreferredContentSizeExtraLarge);

  // Converting from Diorite to Emery (one size up) with the maximum size should be clipped
  pbl_test_assert_eq(prv_convert_content_size_between_platforms(
                         PreferredContentSizeExtraLarge, PlatformTypeDiorite, PlatformTypeEmery),
                     PreferredContentSizeExtraLarge);

  // Converting from Emery to Chalk (one size down) with the minimum size should be clipped
  pbl_test_assert_eq(prv_convert_content_size_between_platforms(
                         PreferredContentSizeSmall, PlatformTypeEmery, PlatformTypeChalk),
                     PreferredContentSizeSmall);
}
