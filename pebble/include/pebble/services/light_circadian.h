/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/backlight.h>

#define BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES 8
//! Minutes the sun's keyframes keep clear of sleep: sunset and dusk end this long before bedtime,
//! and sunrise and noon come this long after waking
#define BACKLIGHT_CIRCADIAN_SLEEP_CLEARANCE 120

//! The most a keyframe may dim, in percent
#define BACKLIGHT_CIRCADIAN_MAX_DIM 75

//! What a keyframe is pinned to. Stored in prefs: append only.
typedef enum BacklightAnchor {
  BacklightAnchor_Time = 0, //!< a fixed local time
  BacklightAnchor_Dawn = 1, //!< civil dawn
  BacklightAnchor_Sunrise = 2,
  BacklightAnchor_Noon = 3, //!< solar noon
  BacklightAnchor_Sunset = 4,
  BacklightAnchor_Dusk = 5, //!< civil dusk
  BacklightAnchor_Bedtime = 6,
  BacklightAnchor_Wake = 7,
  BacklightAnchorCount,
} BacklightAnchor;

typedef struct BacklightKeyframe {
  uint8_t anchor;  //!< ::BacklightAnchor
  uint8_t dim;     //!< percent below the usual brightness
  uint16_t minute; //!< local minute of the day, for ::BacklightAnchor_Time
  uint32_t color;  //!< 0xRRGGBB
} BacklightKeyframe;

typedef struct BacklightCircadian {
  uint8_t count; //!< 1 to ::BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES
  //! Minutes each change takes, ending at its keyframe; 0 interpolates from keyframe to keyframe
  uint8_t transition_minutes;
  uint8_t reserved[2];
  uint16_t bed_minute;  //!< local minute of the day the wearer goes to sleep
  uint16_t wake_minute; //!< local minute of the day the wearer wakes
  BacklightKeyframe keyframes[BACKLIGHT_CIRCADIAN_MAX_KEYFRAMES];
} BacklightCircadian;

//! The local minute of the day of each solar anchor today
typedef struct BacklightSunTimes {
  uint16_t minute[BacklightAnchorCount];
} BacklightSunTimes;

//! Orange overnight and dimmed, cool white at solar noon, dimming from then until bedtime. Not red,
//! which blacks out blue menu highlights.
#define BACKLIGHT_CIRCADIAN_DEFAULT                                                       \
  {                                                                                       \
    .count = 4, .bed_minute = 23 * 60, .wake_minute = 7 * 60,                             \
    .keyframes = {                                                                        \
      {.anchor = BacklightAnchor_Dawn, .dim = 50, .color = 0xFF7F00},                     \
      {.anchor = BacklightAnchor_Noon, .color = BACKLIGHT_COLOR_WHITE},                   \
      {.anchor = BacklightAnchor_Sunset, .dim = 25, .color = BACKLIGHT_COLOR_WARM_WHITE}, \
      {.anchor = BacklightAnchor_Bedtime, .dim = 50, .color = 0xFF7F00},                  \
    }                                                                                     \
  }

//! `minutes` as a minute of the day, however far outside one day it is
int light_minute_of_day(int minutes);

//! Minutes forward round the clock from `from` to `to`
int light_minutes_between(int from, int to);

//! Minutes from `from` to `to` the shorter way round the clock, negative when `to` is earlier
int light_minutes_offset(int from, int to);

//! The 0xRRGGBB color `num` / `den` of the way from `from` to `to`
uint32_t light_blend_color(uint32_t from, uint32_t to, int num, int den);

//! The local minute of the day at which keyframe `index` falls
int light_circadian_keyframe_minute(const BacklightCircadian *config, const BacklightSunTimes *sun,
                                    int index);

//! Minutes the sleep hours have moved keyframe `index` from the sun's own time: positive is later,
//! and 0 for one that does not follow the sun
int light_circadian_keyframe_shift(const BacklightCircadian *config, const BacklightSunTimes *sun,
                                   int index);

//! What the color at one time is made of
typedef struct BacklightBlend {
  uint8_t from;       //!< index of the keyframe last passed
  uint8_t to;         //!< index of the next keyframe
  uint8_t percent;    //!< of the change from `from` to `to`
  uint8_t brightness; //!< percent of the usual brightness
  uint32_t color;     //!< 0xRRGGBB to drive the LED with, scaled by `brightness`
} BacklightBlend;

//! Color at a local minute of the day, blended between the keyframes either side of it.
//! Keyframes may be in any order. `config` must have at least one keyframe.
//! Dawn and sunrise never come before waking, nor sunset and dusk after bedtime, and a late waking
//! pushes noon back.
BacklightBlend light_circadian_blend(const BacklightCircadian *config, const BacklightSunTimes *sun,
                                     int minute);

//! Today's solar anchors, from the location where one is known and the night hours otherwise
BacklightSunTimes light_get_sun_times(void);
