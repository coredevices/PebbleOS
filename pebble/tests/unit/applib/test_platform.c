/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/platform.h>
#include <pebble/process_management/pebble_process_md.h>

PBL_TEST(platform, features_every_platform_has) {
  pbl_test_assert(platform_has_feature(PlatformFeatureMicrophone));
  pbl_test_assert(platform_has_feature(PlatformFeatureHealth));
  pbl_test_assert(platform_has_feature(PlatformFeatureCompass));
}

PBL_TEST(platform, features_some_platforms_have) {
#if defined(CONFIG_PLATFORM_EMERY)
  pbl_test_assert(platform_has_feature(PlatformFeatureSmartstrap));
  pbl_test_assert(platform_has_feature(PlatformFeatureSmartstrapPower));
  pbl_test_assert(platform_has_feature(PlatformFeatureTouch));
  pbl_test_assert(platform_has_feature(PlatformFeatureRGBBacklight));
  pbl_test_assert(platform_has_feature(PlatformFeatureSpeaker));
#elif defined(CONFIG_PLATFORM_FLINT)
  pbl_test_assert(!platform_has_feature(PlatformFeatureSmartstrap));
  pbl_test_assert(!platform_has_feature(PlatformFeatureSmartstrapPower));
  pbl_test_assert(!platform_has_feature(PlatformFeatureTouch));
  pbl_test_assert(!platform_has_feature(PlatformFeatureRGBBacklight));
  pbl_test_assert(platform_has_feature(PlatformFeatureSpeaker));
#elif defined(CONFIG_PLATFORM_GABBRO)
  pbl_test_assert(!platform_has_feature(PlatformFeatureSmartstrap));
  pbl_test_assert(platform_has_feature(PlatformFeatureTouch));
  pbl_test_assert(!platform_has_feature(PlatformFeatureSpeaker));
#else
#error "Not a platform this test knows"
#endif
}

PBL_TEST(platform, features_are_those_the_watch_reports) {
  uint32_t features = 0;
  for (int feature = 0; feature < 32; feature++) {
    if (platform_has_feature((PlatformFeature)feature)) {
      features |= PBL_BIT(feature);
    }
  }
  pbl_test_assert_eq(features, platform_get_features());
}

PBL_TEST(platform, display_shape) {
  pbl_test_assert_eq((bool)(platform_display_is_round()), (bool)(PBL_IF_ROUND_ELSE(true, false)));
}

PBL_TEST(platform, display_color) {
  pbl_test_assert_eq((bool)(platform_display_is_color()), (bool)(PBL_IF_COLOR_ELSE(true, false)));
}

PBL_TEST(platform, unknown_feature) {
  // One an app built with a newer SDK may ask for.
  pbl_test_assert(!platform_has_feature((PlatformFeature)31));
  pbl_test_assert(!platform_has_feature((PlatformFeature)32));
  pbl_test_assert(!platform_has_feature((PlatformFeature)-1));
}

PBL_TEST(platform, type) {
  pbl_test_assert_eq(platform_get_type(), PBL_PLATFORM_TYPE_CURRENT);
}
