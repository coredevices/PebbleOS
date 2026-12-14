/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/backlight.h>
#include <pbl/drivers/sensor.h>

#include <pebble/services/clock.h>
#include <pebble/services/light.h>
#include <pebble/services/light_level.h>
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
#include <pbl/drivers/backlight.h>
#endif
#include "als_screen_compensation.h"

#include <pbl/analytics/analytics.h>
#include <pbl/cron/cron.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/units.h>

#include <pebble/core/events.h>
#include <pebble/core/low_power.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/time.h>

PBL_LOG_MODULE_DEFINE(service_light, CONFIG_SERVICE_LIGHT_LOG_LEVEL);

typedef enum {
  LIGHT_STATE_ON = 1,        // backlight on, no timeouts
  LIGHT_STATE_ON_TIMED = 2,  // backlight on, will start fading after a period
  LIGHT_STATE_ON_FADING = 3, // backlight in the process of fading out
  LIGHT_STATE_OFF = 4,       // backlight off; idle state
} BacklightState;

// the time duration of a fade out from full intensity
const uint32_t LIGHT_FADE_TIME_MS = 500;
// upper bound on fade-out steps
#define LIGHT_FADE_MAX_STEPS 20U
const uint8_t LIGHT_FADE_STEPS = LIGHT_FADE_MAX_STEPS;

/*
 *              ^
 *              |
 *     LIGHT_ON |            +---------------------------------+
 *              |           /                                   \
 *              |          /                                     \
 *              |         /                                       \
 *              |        /                                         \
 *              |       /                                           \
 *  LIGHT_ON/2  |      /+                                           +\
 *              |     / |                                           | \
 *              |    /  |                                           |  \
 *              |   /   |                                           |   \
 *              |  /    |                                           |    \
 *              | /     |                                           |     \
 *              |/      |                                           |      \
 *    LIGHT_OFF +-------|-------------------------------------------|--------->
 *                      |                                           |
 *                      |<----------------------------------------->|
 *                          Integrate over this range for the mean
 */

//! The current state of the backlight (example: ON/ON_TIMED/ON_FADING).
static BacklightState s_light_state;

//! The brightness of the display in a range between 0 and 100
static uint8_t s_current_brightness;

//! Timer to count down from the LIGHT_STATE_ON_TIMED state.
static void light_timer_callback(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_timer, light_timer_callback);

//! Refcount of the number of buttons that are currently pushed
static int s_num_buttons_down;

//! The current app is forcing the light on and off, don't muck with it.
static bool s_user_controlled_state;
static PebbleTask s_user_controlled_task;

//! True while a touch is holding the backlight on. Lets app teardown release a
//! touch whose liftoff was never delivered. Main-only.
static bool s_touch_holding;

//! True while the current lit period was last started or refreshed by touch
//! contact rather than a button, wake gesture or app request.
static bool s_touch_lit;

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
//! The app's requested backlight tint. Valid only when s_app_rgb_override_valid
//! is true; otherwise the LED uses the user default (white).
static uint32_t s_app_rgb_override;
static bool s_app_rgb_override_valid;

//! Count of active modal preempts (notifications, etc.) that temporarily
//! mask any app RGB override. The app's override stays stored; only while
//! this refcount is non-zero is the LED driven to the system color.
//! When the refcount returns to zero, the override (if any) is re-applied.
static uint8_t s_color_preempt_refcount;

static struct pbl_cron_job s_sunrise_job;
static struct pbl_cron_job s_sunset_job;
#endif

//! For temporary disabling backlight (ie: low power mode)
static bool s_backlight_allowed = false;

//! Descending fade-out ladder: intensities that each land on a distinct
//! hardware backlight level (built once when the fade begins)
static uint8_t s_fade_levels[LIGHT_FADE_MAX_STEPS];
static uint8_t s_fade_level_count = 0;
static uint8_t s_fade_level_idx = 0;

//! Dwell time per fade rung, paced so a fade from full intensity takes
//! LIGHT_FADE_TIME_MS
static uint32_t s_fade_step_ms = 0;

//! Mutex to guard all the above state. We have a pattern of taking the lock in the public functions
//! and assuming it's already taken in the prv_ functions.
static PBL_MUTEX_DEFINE(s_mutex);

//! Analytics: Track time-weighted average intensity
static uint64_t s_intensity_time_product_sum;  // Sum of (intensity_pct × time_ms)
static uint64_t s_last_intensity_sample_ticks; // Timestamp of last sample
static uint8_t s_last_sampled_intensity_pct;   // Last intensity percentage sampled
static uint32_t s_total_on_time_ms;            // Total backlight on time tracked internally

#ifdef CONFIG_SENSOR_ALS
#define ALS_SPEC PBL_SENSOR_SPEC(PBL_SENSOR_ILLUMINANCE)

//! Ambient light level below which the backlight turns on
static uint32_t s_dark_threshold;

//! Short-lived cache so back-to-back ALS consumers in the same wake path
//! (prv_light_allowed → prv_backlight_get_intensity, plus a button release
//! that follows the press within the TTL) skip the ~200 ms I2C poll.
static uint32_t s_als_cached_level;
//! Same sample without screen compensation; see prv_get_als_gate_level().
static uint32_t s_als_cached_gate_level;
static uint64_t s_als_cached_ticks;       // 0 = invalid
#define ALS_CACHE_TTL_TICKS (PBL_TICK_HZ) // 1 second

//! Event-gated continuous ALS:
//!
//! Wake-related entry points call prv_als_prime_for_interaction(), which (if
//! not already primed) takes a single sampling hold and
//! starts a release timer for ALS_PRIME_HOLDOFF_MS. Each subsequent wake-y
//! call rearms the timer. When it eventually fires, we drop the prime so the
//! sensor goes back to idle.
//!
//! While primed, the W1160 runs in continuous mode: ALS reads collapse to a
//! plain register read once one IT has elapsed, and the cache hits more often
//! because reads are cheap enough that callers don't gate on them. The
//! holdoff is sized to cover typical multi-wake patterns ("raise wrist, lower,
//! raise again a few seconds later") so we keep sampling across them rather
//! than re-paying the first-IT wait per wake.
static void prv_als_prime_release_callback(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_als_prime_release_timer, prv_als_prime_release_callback);
static bool s_als_primed;
#define ALS_PRIME_HOLDOFF_MS (5000)

//! Holders of continuous sampling: the interaction window and light_ambient_sampling_hold()
static uint8_t s_als_holds;
#define ALS_SAMPLING_MHZ (5000)

//! Sampling is stopped while the backlight shines on the sensor
static bool s_als_suspended;
//! Interval of the continuous sampling in effect, 0 if none
static uint32_t s_als_interval_us;
//! When sampling restarted after the backlight turned off
static uint64_t s_als_resumed_ticks;
#endif

#if defined(CONFIG_DYNAMIC_BACKLIGHT) && defined(CONFIG_SHELL_PREFS)
//! Lux level at which the dynamic backlight ramp reaches the user's max
//! intensity, per mode. Deliberately decoupled from the dark threshold that
//! gates backlight wakes: ramps topping out past it just stay dimmer.
static uint32_t prv_dynamic_mode_full_lux(BacklightDynamicMode mode) {
  switch (mode) {
    case BacklightDynamicMode_Bright:
      return 125;
    case BacklightDynamicMode_Dim:
      return 500;
    case BacklightDynamicMode_Standard:
    default:
      return 250;
  }
}

//! Intensity floor at 0 lux, per mode. Distinct floors keep the modes
//! visually distinguishable in a dark room, where the ramp contributes
//! nothing.
static uint8_t prv_dynamic_mode_floor_intensity(BacklightDynamicMode mode) {
  switch (mode) {
    case BacklightDynamicMode_Bright:
      return 30;
    case BacklightDynamicMode_Dim:
      return 10;
    case BacklightDynamicMode_Standard:
    default:
      return 20;
  }
}
#endif

static void prv_change_state(BacklightState new_state);

#ifdef CONFIG_SENSOR_ALS
//! Caller must hold s_mutex.
static void prv_als_apply_sampling(void) {
  int32_t mhz = (s_als_holds > 0U && !s_als_suspended) ? ALS_SAMPLING_MHZ : 0;
  int ret;

  if (!pbl_sensor_is_ready(ALS)) {
    return;
  }

  ret = pbl_sensor_attr_set(ALS, ALS_SPEC, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz);
  if (ret != 0) {
    // Sensors without the attribute convert on every read
    if (ret != -ENOTSUP) {
      PBL_LOG_ERR("Could not set the ambient light sampling (%d)", ret);
    }
    mhz = 0;
  }

  s_als_interval_us = pbl_sensor_mhz_to_us(mhz);
}

//! Caller must hold s_mutex.
static void prv_als_hold(void) {
  if (s_als_holds++ == 0U) {
    prv_als_apply_sampling();
  }
}

//! Caller must hold s_mutex.
static void prv_als_unhold(void) {
  PBL_ASSERTN(s_als_holds > 0U);
  if (--s_als_holds == 0U) {
    prv_als_apply_sampling();
  }
}

//! Caller must hold s_mutex.
static void prv_als_suspend(bool suspend) {
  s_als_suspended = suspend;
  prv_als_apply_sampling();
  if (!suspend) {
    s_als_resumed_ticks = pbl_uptime_ticks();
  }
}

//! The first conversion after sampling restarts is not done yet: the sensor
//! would only return what it measured with the backlight on.
static bool prv_als_settling(uint64_t now) {
  return s_als_interval_us != 0U &&
         (now - s_als_resumed_ticks) < ((uint64_t)s_als_interval_us * PBL_TICK_HZ / 1000000U);
}

//! Timer callback: holdoff expired, drop the prime so the W1160 stops
//! integrating in the background. Runs on the high priority work queue.
static void prv_als_prime_release_callback(struct pbl_work *work) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_als_primed) {
    s_als_primed = false;
    prv_als_unhold();
  }
  pbl_mutex_unlock(&s_mutex);
}

//! Open or extend an "interaction window" during which the W1160 is held in
//! continuous-sampling mode. Call from any wake-event-y entry point before
//! consulting ALS. Caller must hold s_mutex.
static void prv_als_prime_for_interaction(void) {
  if (!s_als_primed) {
    if (s_current_brightness == 0) {
      s_als_cached_ticks = 0;
    }
    s_als_primed = true;
    prv_als_hold();
  }
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_als_prime_release_timer,
                              PBL_MSEC(ALS_PRIME_HOLDOFF_MS));
}

static void prv_als_sample(void) {
  uint64_t now = pbl_uptime_ticks();
  const bool cache_valid =
      s_als_cached_ticks != 0 &&
      (s_current_brightness > 0 || (now - s_als_cached_ticks) < ALS_CACHE_TTL_TICKS ||
       prv_als_settling(now));
  if (cache_valid) {
    return;
  }

  // A read now would see the backlight
  if (s_als_suspended) {
    return;
  }

  int32_t gate = 0;
  int ret = pbl_sensor_read(ALS, ALS_SPEC, CONFIG_SERVICE_LIGHT_LUX_SCALE, &gate, nullptr);

  // A failed read keeps the last good reading instead of caching 0; a
  // saturated one is still a reading.
  if ((ret != 0 && ret != -ERANGE) || gate < 0) {
    return;
  }
  uint32_t level = (uint32_t)gate;
#if defined(CONFIG_ALS_SCREEN_COMPENSATION) && defined(CONFIG_SHELL_PREFS)
  // The ALS sits under the display; correct the reading for the transmittance
  // of the pixels in front of the sensor. Done once at ingest so every consumer
  // but the wake gate sees a screen-corrected value, and the cache below
  // throttles the framebuffer scan to at most once per TTL.
  level = als_compensation_correct(level, light_get_ambient_lux_max());
#endif
  s_als_cached_level = level;
  s_als_cached_gate_level = (uint32_t)gate;
  s_als_cached_ticks = now;
}

static uint32_t prv_get_als_level(void) {
  prv_als_sample();
  return s_als_cached_level;
}

//! Level the wake gate compares against the dark threshold. Compensation only
//! ever raises a reading, and an over-estimate refuses a wake the user needs,
//! so the gate uses the uncompensated value: dark screen content can at worst
//! let the backlight on in a lit room, never keep it off in a dim one.
static uint32_t prv_get_als_gate_level(void) {
  prv_als_sample();
  return s_als_cached_gate_level;
}
#else
static void prv_als_prime_for_interaction(void) {
}

static uint32_t prv_get_als_level(void) {
  return 0U;
}

static uint32_t prv_get_als_gate_level(void) {
  return 0U;
}
#endif

uint32_t light_get_ambient_lux(void) {
  return prv_get_als_level();
}

void light_ambient_sampling_hold(void) {
#ifdef CONFIG_SENSOR_ALS
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  prv_als_hold();
  pbl_mutex_unlock(&s_mutex);
#endif
}

void light_ambient_sampling_release(void) {
#ifdef CONFIG_SENSOR_ALS
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  prv_als_unhold();
  pbl_mutex_unlock(&s_mutex);
#endif
}

uint32_t light_get_ambient_gate_lux(void) {
  return prv_get_als_gate_level();
}

uint32_t light_get_ambient_lux_max(void) {
#ifdef CONFIG_SENSOR_ALS
  int32_t range_mlx;

  if (pbl_sensor_attr_get(ALS, ALS_SPEC, PBL_SENSOR_ATTR_RANGE, &range_mlx) == 0 && range_mlx > 0) {
    return (uint32_t)PBL_MIN((uint64_t)range_mlx * CONFIG_SERVICE_LIGHT_LUX_SCALE / 1000U,
                             (uint64_t)UINT32_MAX);
  }
#endif
  return UINT32_MAX;
}

void light_set_dark_threshold(uint32_t threshold) {
#ifdef CONFIG_SENSOR_ALS
  s_dark_threshold = threshold;
#endif
}

AmbientLightLevel light_level_to_enum(uint32_t lux) {
#ifdef CONFIG_SENSOR_ALS
  const uint32_t delta = CONFIG_SERVICE_LIGHT_DARK_THRESHOLD_DELTA;

  if (!pbl_sensor_is_ready(ALS)) {
    return AmbientLightLevelUnknown;
  }

  if (lux < (s_dark_threshold - delta)) {
    return AmbientLightLevelVeryDark;
  } else if (lux < s_dark_threshold) {
    return AmbientLightLevelDark;
  } else if (lux < (s_dark_threshold + delta)) {
    return AmbientLightLevelLight;
  } else {
    return AmbientLightLevelVeryLight;
  }
#else
  return AmbientLightLevelUnknown;
#endif
}

static bool prv_als_is_light(void) {
#ifdef CONFIG_SENSOR_ALS
  return prv_get_als_gate_level() > s_dark_threshold;
#else
  return false;
#endif
}

static void light_timer_callback(struct pbl_work *work) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  prv_change_state(LIGHT_STATE_ON_FADING);
  pbl_mutex_unlock(&s_mutex);
}

static uint8_t prv_backlight_get_intensity(void) {
  // low_power_mode backlight intensity (25% of max brightness)
  const uint8_t backlight_low_power_intensity = 25;

  if (low_power_is_active()) {
    return backlight_low_power_intensity;
  }

#if defined(CONFIG_DYNAMIC_BACKLIGHT) && defined(CONFIG_SHELL_PREFS)
  // Dynamic backlight: linear ramp from the mode's floor intensity at 0 lux up
  // to 100% at the mode's full-brightness lux level, then clamped to user_max.
  // This keeps the slope independent of the user's brightness preference, so a
  // user who caps their max at e.g. 60% still hits that cap partway up the ALS
  // range rather than only at the brightest end. prv_light_allowed()
  // independently rejects wakes above the dark threshold; paths that bypass it
  // (app-driven force-on, ambient-sensor pref off) sensibly land at user_max
  // here.
  const BacklightDynamicMode mode = backlight_get_dynamic_mode();
  if (mode != BacklightDynamicMode_Off) {
    const uint8_t floor_intensity = prv_dynamic_mode_floor_intensity(mode);
    const uint8_t user_max = backlight_get_intensity();
    const uint32_t als = prv_get_als_level();
    const uint32_t full_lux = prv_dynamic_mode_full_lux(mode);

    if (user_max <= floor_intensity) {
      return user_max;
    }
    if (als >= full_lux) {
      return user_max;
    }
    const uint32_t ramped = floor_intensity + ((100 - floor_intensity) * als) / full_lux;
    return (ramped > user_max) ? user_max : (uint8_t)ramped;
  }
#endif

  return backlight_get_intensity();
}

static void prv_update_intensity_analytics(uint8_t new_intensity_pct) {
  uint64_t now_ticks = pbl_uptime_ticks();

  // Calculate time delta in ms since last sample
  if (s_last_intensity_sample_ticks > 0) {
    uint32_t time_delta_ms = ((now_ticks - s_last_intensity_sample_ticks) * 1000) / PBL_TICK_HZ;

    // Accumulate intensity × time for weighted average calculation
    // Use last sampled intensity for the period that just elapsed
    s_intensity_time_product_sum += (uint64_t)s_last_sampled_intensity_pct * time_delta_ms;

    // Track total on-time when intensity is above zero
    if (s_last_sampled_intensity_pct > 0) {
      s_total_on_time_ms += time_delta_ms;
    }
  }

  // Update tracking variables
  s_last_intensity_sample_ticks = now_ticks;
  s_last_sampled_intensity_pct = new_intensity_pct;
}

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
static bool prv_day_night_schedule_valid(void) {
  const uint16_t sunrise = backlight_get_sunrise_minute();
  const uint16_t sunset = backlight_get_sunset_minute();

  return backlight_day_night_color_is_enabled() && sunrise < PBL_MIN_PER_DAY &&
         sunset < PBL_MIN_PER_DAY && sunrise != sunset;
}

static bool prv_is_daytime(const struct pbl_tm *now) {
  const uint16_t minute = now->tm_hour * PBL_MIN_PER_HOUR + now->tm_min;
  const uint16_t sunrise = backlight_get_sunrise_minute();
  const uint16_t sunset = backlight_get_sunset_minute();

  if (sunrise < sunset) {
    return minute >= sunrise && minute < sunset;
  }
  return minute >= sunrise || minute < sunset;
}

//! LED color to drive when no app has set an override: the user's day color,
//! or the night color while the day/night schedule says so.
static uint32_t prv_get_system_color(void) {
  if (!prv_day_night_schedule_valid()) {
    return backlight_get_default_color();
  }

  struct pbl_tm now;
  clock_get_time_tm(&now);
  return prv_is_daytime(&now) ? backlight_get_default_color() : backlight_get_night_color();
}

static int prv_apply_rgb_color(void) {
  const bool preempted = (s_color_preempt_refcount > 0);
  const uint32_t color =
      (preempted || !s_app_rgb_override_valid) ? prv_get_system_color() : s_app_rgb_override;
  return pbl_backlight_set_color(BACKLIGHT, color);
}

static void prv_apply_system_color_locked(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_light_state != LIGHT_STATE_OFF) {
    prv_apply_rgb_color();
  }
  pbl_mutex_unlock(&s_mutex);
}

static void prv_day_night_cron_callback(struct pbl_cron_job *job, void *data) {
  prv_apply_system_color_locked();
  pbl_cron_job_schedule(job);
}

static void prv_schedule_daily_job(struct pbl_cron_job *job, uint16_t minute_of_day) {
  *job = (struct pbl_cron_job){
    .cb = prv_day_night_cron_callback,
    .minute = minute_of_day % PBL_MIN_PER_HOUR,
    .hour = minute_of_day / PBL_MIN_PER_HOUR,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
  };
  pbl_cron_job_schedule(job);
}

void light_handle_color_prefs_changed(void) {
  pbl_cron_job_unschedule(&s_sunrise_job);
  pbl_cron_job_unschedule(&s_sunset_job);
  if (prv_day_night_schedule_valid()) {
    prv_schedule_daily_job(&s_sunrise_job, backlight_get_sunrise_minute());
    prv_schedule_daily_job(&s_sunset_job, backlight_get_sunset_minute());
  }
  prv_apply_system_color_locked();
}

void light_handle_clock_change(void) {
  prv_apply_system_color_locked();
}
#endif

static void prv_change_brightness(uint8_t new_brightness) {
  // Scale the 0-100% to the maximum value allowed in hardware
  uint8_t scaled_brightness =
      PBL_DIV_ROUND_UP(new_brightness * (uint16_t)CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT, 100U);

  // Bleed-through gate around backlight 0↔on edges: while the LED is
  // illuminating the cover glass, the photodiode would measure it. Sampling
  // stops and the level read before stays cached until the first conversion
  // after the backlight is off.
  const bool turning_on = (s_current_brightness == 0U) && (new_brightness > 0U);
#ifdef CONFIG_SENSOR_ALS
  const bool turning_off = (s_current_brightness > 0U) && (new_brightness == 0U);
#endif

  if (new_brightness == 0U) {
    PBL_ANALYTICS_TIMER_STOP(backlight_on_time_ms);
  } else {
    PBL_ANALYTICS_TIMER_START(backlight_on_time_ms);
  }

  prv_update_intensity_analytics(scaled_brightness);

#ifdef CONFIG_SENSOR_ALS
  if (turning_on) {
    prv_als_suspend(true);
  }
#endif
#ifdef CONFIG_BACKLIGHT
  int ret = pbl_backlight_set_brightness(BACKLIGHT, scaled_brightness);
#else
  int ret = 0;
#endif
#ifdef CONFIG_SENSOR_ALS
  if (turning_off) {
    prv_als_suspend(false);
  }
#endif
  s_current_brightness = new_brightness;

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  // pbl_backlight_set_brightness() re-applies the last RGB color at the new
  // intensity; follow up with the app override (or default white) so the
  // LED reflects the current color request for this state change.
  const int color_ret = prv_apply_rgb_color();
  if (ret == 0) {
    ret = color_ret;
  }
#endif

  // Only when turning on, not on every step of a fade
  if (turning_on && ret != 0) {
    PBL_LOG_WRN("Could not turn the backlight on (%d)", ret);
  }
}

//! Hardware backlight level a given intensity would produce.
static uint8_t prv_hw_level(uint8_t intensity) {
#ifdef CONFIG_BACKLIGHT
  return pbl_backlight_get_level(
      BACKLIGHT,
      PBL_DIV_ROUND_UP(intensity * (uint16_t)CONFIG_SERVICE_LIGHT_BACKLIGHT_ON_PERCENT, 100U));
#else
  return 0U;
#endif
}

//! Build the descending ladder of intensities below `from` that each produce
//! a distinct hardware backlight level. On boards with continuous control
//! this is the classic LIGHT_FADE_STEPS-tick ramp; on quantized backlights
//! (e.g. the AW9364E's 16 codes) redundant steps collapse so every rung is a
//! visible change. `levels` must hold LIGHT_FADE_MAX_STEPS entries.
static uint8_t prv_build_fade_ladder(uint8_t from, uint8_t *levels) {
  if (from == 0U) {
    return 0U;
  }

  const uint8_t step = PBL_DIV_ROUND_UP(from, LIGHT_FADE_MAX_STEPS);
  uint8_t count = 0;
  uint8_t prev_hw = prv_hw_level(from);

  for (int16_t candidate = (int16_t)from - step; candidate > 0; candidate -= step) {
    const uint8_t hw = prv_hw_level((uint8_t)candidate);
    if (hw != prev_hw) {
      levels[count++] = (uint8_t)candidate;
      prev_hw = hw;
    }
  }
  return count;
}

static void prv_change_state(BacklightState new_state) {
  BacklightState old_state = s_light_state;
  s_light_state = new_state;

  // Calculate the new brightness and reset any timers based on our state.
  uint8_t new_brightness = 0;

  switch (new_state) {
    case LIGHT_STATE_ON:
      new_brightness = prv_backlight_get_intensity();
      pbl_delayed_work_cancel(&s_timer);
      break;
    case LIGHT_STATE_ON_TIMED:
      new_brightness = prv_backlight_get_intensity();

      // Schedule the timer to move us from the ON_TIMED state to the ON_FADING state
      pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_timer,
                                  PBL_MSEC(backlight_get_timeout_ms()));
      break;
    case LIGHT_STATE_ON_FADING:
      // Build the fade ladder only when we first enter fading state. Pacing
      // is normalized to a full-intensity fade, so fades from dimmer levels
      // walk fewer rungs at the same rate and finish sooner.
      if (old_state != LIGHT_STATE_ON_FADING) {
        uint8_t scratch[LIGHT_FADE_MAX_STEPS];
        s_fade_step_ms = LIGHT_FADE_TIME_MS / (prv_build_fade_ladder(100U, scratch) + 1U);
        s_fade_level_count = prv_build_fade_ladder(s_current_brightness, s_fade_levels);
        s_fade_level_idx = 0;
      }

      if (s_fade_level_idx >= s_fade_level_count) {
        new_brightness = 0;
        s_light_state = LIGHT_STATE_OFF;
      } else {
        new_brightness = s_fade_levels[s_fade_level_idx++];

        // Reschedule the timer so we step down the brightness again.
        pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_timer, PBL_MSEC(s_fade_step_ms));
      }
      break;
    case LIGHT_STATE_OFF:
      new_brightness = 0;
      pbl_delayed_work_cancel(&s_timer);
      break;
  }

  if (s_light_state == LIGHT_STATE_OFF) {
    s_touch_lit = false;
  }

  if (s_current_brightness != new_brightness) {
    prv_change_brightness(new_brightness);
  } else if (new_state == LIGHT_STATE_ON || new_state == LIGHT_STATE_ON_TIMED) {
    // A user-initiated wake with unchanged brightness would otherwise
    // short-circuit. Re-apply the driver state so the hardware is brought back
    // in sync if it has drifted from what the firmware believes.
#ifdef CONFIG_BACKLIGHT
    (void)pbl_backlight_refresh(BACKLIGHT);
#endif
  }

  // Notify subscribers when the backlight transitions between on and off.
  // Treat any non-OFF state as "on" so apps see a single edge per wake.
  const bool was_on = (old_state != LIGHT_STATE_OFF);
  const bool is_on = (s_light_state != LIGHT_STATE_OFF);
  if (was_on != is_on) {
    PebbleEvent event = {
      .type = PEBBLE_BACKLIGHT_EVENT,
      .backlight = {
        .is_on = is_on,
      },
    };
    event_put(&event);
  }
}

static bool prv_light_allowed(void) {
  if (!s_backlight_allowed) {
    return false;
  }

  if (backlight_is_enabled()) {
    if (backlight_is_ambient_sensor_enabled()) {
      // If the light is off and it's bright outside, don't allow the light to turn on
      // (we don't need it!). Grab the mutex here so that the timer state machine doesn't change
      // the light brightness while we're checking the ambient light levels.
      bool allowed = !((s_current_brightness == 0) && prv_als_is_light());
      return allowed;
    } else {
      return true;
    }
  } else {
    return false;
  }
}

void light_init(void) {
#ifdef CONFIG_SENSOR_ALS
  s_dark_threshold = CONFIG_SERVICE_LIGHT_DARK_THRESHOLD;
#endif
  s_light_state = LIGHT_STATE_OFF;
  s_current_brightness = 0;
  s_num_buttons_down = 0;
  s_user_controlled_state = false;
  s_touch_holding = false;
  s_touch_lit = false;
  s_fade_level_count = 0;
  s_fade_level_idx = 0;

  // Initialize intensity analytics tracking
  s_intensity_time_product_sum = 0;
  s_last_intensity_sample_ticks = 0;
  s_last_sampled_intensity_pct = 0;
  s_total_on_time_ms = 0;

#ifdef CONFIG_SENSOR_ALS
  s_als_cached_level = 0;
  s_als_cached_ticks = 0;

  s_als_primed = false;
  s_als_holds = 0U;
  s_als_suspended = false;
  s_als_interval_us = 0U;
#endif
}

static void prv_button_pressed(bool touch) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  s_touch_lit = touch;
  s_num_buttons_down++;
  if (s_num_buttons_down > 4) {
    PBL_LOG_ERR("More buttons were pressed than have been released.");
    s_num_buttons_down = 0;
  }

  prv_als_prime_for_interaction();

  // set the state to be on; releasing buttons will start the timer counting down
  if (prv_light_allowed()) {
    // A touch alone only lights for the timeout, so a resting contact can't keep it on
    const bool timed = touch && s_num_buttons_down == 1 && !s_user_controlled_state;
    prv_change_state(timed ? LIGHT_STATE_ON_TIMED : LIGHT_STATE_ON);
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_button_pressed(void) {
  prv_button_pressed(false);
}

void light_button_released(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  s_num_buttons_down--;
  if (s_num_buttons_down < 0) {
    PBL_LOG_ERR("More buttons were released than have been pressed.");
    s_num_buttons_down = 0;
  }

  if (s_num_buttons_down == 0 && s_light_state == LIGHT_STATE_ON && !s_user_controlled_state) {
    // no more buttons pressed: wait for a bit and then start the fade-out timer
    prv_change_state(LIGHT_STATE_ON_TIMED);
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_touch_down(void) {
  // Mirror a touch onto the button refcount, coalescing repeats to one ref.
  if (s_touch_holding) {
    return;
  }
  s_touch_holding = true;
  prv_button_pressed(true);
}

void light_touch_moved(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  if (s_touch_holding && s_num_buttons_down == 1 && !s_user_controlled_state &&
      s_light_state != LIGHT_STATE_ON && prv_light_allowed()) {
    prv_change_state(LIGHT_STATE_ON_TIMED);
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_touch_up(void) {
  if (!s_touch_holding) {
    return;
  }
  s_touch_holding = false;
  light_button_released();
}

void light_enable_interaction(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  s_touch_lit = false;

  // if some buttons are held or light_enable is asserted, do nothing
  if (s_num_buttons_down > 0 || s_light_state == LIGHT_STATE_ON) {
    pbl_mutex_unlock(&s_mutex);
    return;
  }

  prv_als_prime_for_interaction();

  if (prv_light_allowed()) {
    prv_change_state(LIGHT_STATE_ON_TIMED);
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_enable(bool enable) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  s_touch_lit = false;

  // This function is a bit of a black sheep - it dives in and messes with the normal
  // flow of the state machine.
  // We don't actually use it, but it is now documented and used in the SDK, so
  // I am reluctant to chop it out.

  s_user_controlled_state = enable;
  s_user_controlled_task = pebble_task_get_current();

  if (enable) {
    prv_change_state(LIGHT_STATE_ON);
  } else if (s_num_buttons_down == 0) {
    // reset the state if someone calls light_enable(false);
    // (unless there are buttons pressed, then leave the backlight on)
    prv_change_state(LIGHT_STATE_OFF);
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_enable_respect_settings(bool enable) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  s_touch_lit = false;

  s_user_controlled_state = enable;
  s_user_controlled_task = pebble_task_get_current();

  if (enable) {
    prv_als_prime_for_interaction();
    if (prv_light_allowed()) {
      prv_change_state(LIGHT_STATE_ON);
    }
  } else if (s_num_buttons_down == 0) {
    prv_change_state(LIGHT_STATE_OFF);
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_reset_user_controlled_by_task(PebbleTask task) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  if (s_user_controlled_state && s_user_controlled_task == task) {
    s_user_controlled_state = false;

    if (s_num_buttons_down == 0) {
      prv_change_state(LIGHT_STATE_OFF);
    }
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_set_color_rgb888(uint32_t rgb) {
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  s_app_rgb_override = rgb & 0x00FFFFFF;
  s_app_rgb_override_valid = true;
  if (s_light_state != LIGHT_STATE_OFF) {
    prv_apply_rgb_color();
  }
  pbl_mutex_unlock(&s_mutex);
#else
  (void)rgb;
#endif
}

void light_set_system_color(void) {
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_app_rgb_override_valid) {
    s_app_rgb_override_valid = false;
    if (s_light_state != LIGHT_STATE_OFF) {
      prv_apply_rgb_color();
    }
  }
  pbl_mutex_unlock(&s_mutex);
#endif
}

void light_system_color_request(void) {
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_color_preempt_refcount < UINT8_MAX) {
    s_color_preempt_refcount++;
  }
  if (s_color_preempt_refcount == 1 && s_light_state != LIGHT_STATE_OFF) {
    prv_apply_rgb_color();
  }
  pbl_mutex_unlock(&s_mutex);
#endif
}

void light_system_color_release(void) {
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_color_preempt_refcount > 0) {
    s_color_preempt_refcount--;
    if (s_color_preempt_refcount == 0 && s_light_state != LIGHT_STATE_OFF) {
      prv_apply_rgb_color();
    }
  }
  pbl_mutex_unlock(&s_mutex);
#endif
}

static void prv_light_reset_to_timed_mode(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  if (s_user_controlled_state) {
    s_user_controlled_state = false;
    prv_als_prime_for_interaction();
    if (prv_light_allowed()) {
      prv_change_state(LIGHT_STATE_ON_TIMED);
    }
  }

  pbl_mutex_unlock(&s_mutex);
}

void light_toggle_enabled(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  // Toggling the setting is the user's only escape hatch if some path left
  // s_user_controlled_state stuck on. Clear it here so a subsequent button
  // release will actually start the auto-off timer.
  s_user_controlled_state = false;

  backlight_set_enabled(!backlight_is_enabled());
  if (prv_light_allowed()) {
    prv_change_state(LIGHT_STATE_ON_TIMED);
  } else {
    prv_change_state(LIGHT_STATE_OFF);
  }
  pbl_mutex_unlock(&s_mutex);
}

void light_toggle_ambient_sensor_enabled(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  s_user_controlled_state = false;
  backlight_set_ambient_sensor_enabled(!backlight_is_ambient_sensor_enabled());
  if (prv_light_allowed() && !prv_als_is_light()) {
    prv_change_state(LIGHT_STATE_ON_TIMED);
  } else {
    prv_change_state(LIGHT_STATE_OFF);
    // TODO: when the backlight has timed off or you're toggling from no ambient
    // (always light on buttons) to ambient, it turns on and immediately off if it's
    // bright out.
  }
  pbl_mutex_unlock(&s_mutex);
}

#ifdef CONFIG_DYNAMIC_BACKLIGHT
void light_set_dynamic_mode(BacklightDynamicMode mode) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  backlight_set_dynamic_mode(mode);
  // Briefly turn the light on so the user sees the new mode's brightness.
  if (prv_light_allowed()) {
    prv_change_state(LIGHT_STATE_ON_TIMED);
  }
  pbl_mutex_unlock(&s_mutex);
}
#endif

void light_allow(bool allowed) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_backlight_allowed && !allowed) {
    prv_change_state(LIGHT_STATE_OFF);
  }
  s_backlight_allowed = allowed;
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(bool, sys_light_is_on) {
  return light_is_on();
}

PBL_SYSCALL(void, sys_light_enable_interaction) {
  light_enable_interaction();
}

PBL_SYSCALL(void, sys_light_enable, (VAL, bool, enable)) {
  light_enable(enable);
}

PBL_SYSCALL(void, sys_light_enable_respect_settings, (VAL, bool, enable)) {
  light_enable_respect_settings(enable);
}

PBL_SYSCALL(void, sys_light_reset_to_timed_mode) {
  prv_light_reset_to_timed_mode();
}

PBL_SYSCALL(void, sys_light_set_color_rgb888, (VAL, uint32_t, rgb)) {
  light_set_color_rgb888(rgb);
}

PBL_SYSCALL(void, sys_light_set_system_color) {
  light_set_system_color();
}

extern BacklightBehaviour backlight_get_behaviour(void);

uint8_t light_get_current_brightness_percent(void) {
  return s_current_brightness;
}

bool light_is_on(void) {
  return s_light_state != LIGHT_STATE_OFF;
}

bool light_is_lit_by_touch(void) {
  return light_is_on() && s_touch_lit;
}

static void prv_collect_backlight_stats(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  // Capture one final sample to account for time since last brightness change
  prv_update_intensity_analytics(s_current_brightness);

  // Calculate time-weighted average intensity using internally tracked on-time
  uint32_t avg_intensity_pct = 0;
  if (s_total_on_time_ms > 0) {
    // Calculate weighted average: sum(intensity × time) / total_time
    avg_intensity_pct = s_intensity_time_product_sum / s_total_on_time_ms;
  }

  PBL_ANALYTICS_SET_UNSIGNED(backlight_avg_intensity_pct, avg_intensity_pct);

  // Reset accumulators for next period
  s_intensity_time_product_sum = 0;
  s_total_on_time_ms = 0;
  s_last_intensity_sample_ticks = pbl_uptime_ticks();

  pbl_mutex_unlock(&s_mutex);
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_backlight_stats);

#if UNITTEST
struct pbl_delayed_work *light_test_get_timer(void) {
  return &s_timer;
}
#endif
