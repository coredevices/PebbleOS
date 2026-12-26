/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/math.h>
#include <pbl/util/units.h>

#include <pebble/services/light_circadian.h>

int light_minute_of_day(int minutes) {
  return (minutes % PBL_MIN_PER_DAY + PBL_MIN_PER_DAY) % PBL_MIN_PER_DAY;
}

int light_minutes_between(int from, int to) {
  return light_minute_of_day(to - from);
}

int light_minutes_offset(int from, int to) {
  const int half = PBL_MIN_PER_DAY / 2;
  return light_minutes_between(from, to + half) - half;
}

uint32_t light_blend_color(uint32_t from, uint32_t to, int num, int den) {
  uint32_t color = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const int start = (from >> shift) & 0xFF;
    const int end = (to >> shift) & 0xFF;
    color |= (uint32_t)(start + (end - start) * num / den) << shift;
  }
  return color;
}

//! Where a solar keyframe falls today. The sun is held clear of sleep, so that daylight colors
//! never reach the wearer's night.
static int prv_solar_minute(const BacklightCircadian *config, const BacklightSunTimes *sun,
                            BacklightAnchor anchor) {
  const int at = sun->minute[anchor];
  // Count from solar noon, so that a sunset after midnight is still late
  const int noon = sun->minute[BacklightAnchor_Noon];
  if (anchor == BacklightAnchor_Sunset || anchor == BacklightAnchor_Dusk) {
    const int latest =
        light_minutes_between(noon, config->bed_minute) - BACKLIGHT_CIRCADIAN_SLEEP_CLEARANCE;
    return light_minute_of_day(noon + PBL_MIN(light_minutes_between(noon, at), PBL_MAX(latest, 0)));
  }
  // The morning waits for waking, and sunrise and noon for a while after it
  const int lag = (anchor == BacklightAnchor_Dawn) ? 0 : BACKLIGHT_CIRCADIAN_SLEEP_CLEARANCE;
  const int earliest = light_minutes_between(config->wake_minute, noon) - lag;
  // Waking close to solar noon takes sunrise and noon past it
  if (earliest < 0) {
    return light_minute_of_day(config->wake_minute + lag);
  }
  return light_minute_of_day(noon - PBL_MIN(light_minutes_between(at, noon), earliest));
}

int light_circadian_keyframe_minute(const BacklightCircadian *config, const BacklightSunTimes *sun,
                                    int index) {
  const BacklightKeyframe *keyframe = &config->keyframes[index];
  switch (keyframe->anchor) {
    case BacklightAnchor_Time:
      return keyframe->minute;
    case BacklightAnchor_Bedtime:
      return config->bed_minute;
    case BacklightAnchor_Wake:
      return config->wake_minute;
    default:
      return prv_solar_minute(config, sun, keyframe->anchor);
  }
}

int light_circadian_keyframe_shift(const BacklightCircadian *config, const BacklightSunTimes *sun,
                                   int index) {
  const BacklightAnchor anchor = config->keyframes[index].anchor;
  if (anchor == BacklightAnchor_Time || anchor > BacklightAnchor_Dusk) {
    return 0;
  }
  return light_minutes_offset(sun->minute[anchor],
                              light_circadian_keyframe_minute(config, sun, index));
}

BacklightBlend light_circadian_blend(const BacklightCircadian *config, const BacklightSunTimes *sun,
                                     int minute) {
  BacklightBlend blend = {};
  int since = PBL_MIN_PER_DAY;
  int until = PBL_MIN_PER_DAY + 1;

  for (int i = 0; i < config->count; i++) {
    const int at = light_circadian_keyframe_minute(config, sun, i);
    const int ago = light_minutes_between(at, minute);
    if (ago < since) {
      since = ago;
      blend.from = i;
    }
    // A keyframe at this very minute is only "before" us, so "after" is a full day away
    const int ahead = light_minutes_between(minute, at);
    const int remaining = ahead ? ahead : PBL_MIN_PER_DAY;
    if (remaining < until) {
      until = remaining;
      blend.to = i;
    }
  }

  int done = since;
  int length = since + until;
  if (config->transition_minutes) {
    // Hold the last keyframe until the change into the next one is due
    length = PBL_MIN(config->transition_minutes, since + until);
    done = PBL_MAX(length - until, 0);
  }

  const BacklightKeyframe *before = &config->keyframes[blend.from];
  const BacklightKeyframe *after = &config->keyframes[blend.to];
  blend.percent = done * 100 / length;
  blend.brightness = 100 - before->dim - (after->dim - before->dim) * done / length;
  const uint32_t color = light_blend_color(before->color, after->color, done, length);
  blend.color = light_blend_color(0, color, blend.brightness, 100);
  return blend;
}
