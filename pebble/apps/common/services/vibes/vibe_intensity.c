/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/services/vibes/vibe_intensity.h>

uint8_t get_strength_for_intensity(VibeIntensity intensity) {
  switch (intensity) {
    case VibeIntensityLow:
      return 40;
    case VibeIntensityMedium:
      return CONFIG_SERVICE_VIBES_MEDIUM_PERCENT;
    case VibeIntensityHigh:
      return 100;
    default:
      return 100;
  }
}

void vibe_intensity_init(void) {
  vibe_intensity_set(vibe_intensity_get());
}

void vibe_intensity_set(VibeIntensity intensity) {
  vibes_set_default_vibe_strength(get_strength_for_intensity(intensity));
}

VibeIntensity vibe_intensity_get(void) {
  return alerts_preferences_get_vibe_intensity();
}

const char *vibe_intensity_get_string_for_intensity(VibeIntensity intensity) {
  switch (intensity) {
    case VibeIntensityLow: {
      /// Standard vibration pattern option that has a low intensity
      return pbl_i18n_noop("Standard - Low");
    }
    case VibeIntensityMedium: {
      /// Standard vibration pattern option that has a medium intensity
      return pbl_i18n_noop("Standard - Medium");
    }
    case VibeIntensityHigh: {
      /// Standard vibration pattern option that has a high intensity
      return pbl_i18n_noop("Standard - High");
    }
    default: {
      return nullptr;
    }
  }
}

VibeIntensity vibe_intensity_cycle_next(VibeIntensity intensity) {
  return (intensity + 1) % VibeIntensityNum;
}
