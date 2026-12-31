/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

/**
 * @defgroup services_vibe_pattern Vibe patterns
 * @ingroup services
 * @brief Vibration motor sequencing and strength control.
 *
 * Plays queued patterns of (duration, strength) steps and effects on the haptic actuator.
 * Strengths range from 0, off, to 100. Each pattern has an owner, so cancellation can be scoped:
 * a notification dismiss must not stop an alarm vibe.
 *
 * Kernel code tags the next pattern before starting it, and later clears only its own:
 *
 * @code{.c}
 * vibe_pattern_set_owner(VibePatternOwner_Alarm);
 * vibes_long_pulse();
 * ...
 * vibe_pattern_clear_for_owner(VibePatternOwner_Alarm);
 * @endcode
 * @{
 */

/** @brief Full strength. */
#define VIBE_STRENGTH_MAX 100
/** @brief Stopped. */
#define VIBE_STRENGTH_OFF 0

/** @brief Short effects, played by the haptics driver where it has them. */
typedef enum VibeEffect {
  /** Lightest effect. */
  VibeEffect_Tick = 0,
  /** Sharp tap. */
  VibeEffect_Click,
  /** Heavy tap. */
  VibeEffect_Thud,
} VibeEffect;

/** @brief Source that started a vibe pattern. */
typedef enum VibePatternOwner {
  /** Untagged kernel vibes, the default. */
  VibePatternOwner_Other = 0,
  /** Vibes started by the app task; cleared on app cleanup. */
  VibePatternOwner_App,
  /** Notification vibes. */
  VibePatternOwner_Notification,
  /** Phone call vibes. */
  VibePatternOwner_PhoneCall,
  /** Alarm vibes. */
  VibePatternOwner_Alarm,
  /** Vibes started by the worker task; cleared on worker cleanup. */
  VibePatternOwner_Worker,
} VibePatternOwner;

/** @brief Initialize the service. */
void vibes_init();

/**
 * @brief Get the strength the motor is currently driven at.
 *
 * @return Strength, 0 when off to 100.
 */
int32_t vibes_get_vibe_strength(void);

/**
 * @brief Get the time since the motor was last active.
 *
 * Measured from when it was last turned on, or last turned off. Used to suppress false shake and
 * tap detections caused by vibration.
 *
 * @return Milliseconds, or @c UINT32_MAX if the motor has not run since boot.
 */
uint32_t vibes_get_time_since_last_vibe_ms(void);

/**
 * @brief Set the default strength, from the vibration strength setting.
 *
 * @param vibe_strength_default Strength, 0 to 100.
 */
void vibes_set_default_vibe_strength(int32_t vibe_strength_default);

/**
 * @brief Runlevel hook.
 *
 * Turns the motor off before disabling. Patterns do not drive the motor while disabled.
 *
 * @param enable True to enable vibrations.
 */
void vibe_service_set_enabled(bool enable);

/**
 * @brief Set the owner of the next pattern.
 *
 * Consumed when the first step of the next pattern is queued. Without it, patterns from the app
 * and worker tasks are owned by #VibePatternOwner_App and #VibePatternOwner_Worker, and others
 * by #VibePatternOwner_Other.
 *
 * @param owner Owner of the next pattern.
 */
void vibe_pattern_set_owner(VibePatternOwner owner);

/**
 * @brief Stop the current pattern if owned by @p owner.
 *
 * Does nothing otherwise.
 *
 * @param owner Owner whose pattern to stop.
 */
void vibe_pattern_clear_for_owner(VibePatternOwner owner);

/**
 * @brief Queue a step of the next pattern.
 *
 * @param duration_ms Duration, capped to 10 s.
 * @param strength Strength, clamped to 100; 0 or less pauses.
 * @return True if queued, false while a pattern plays or the queue is full.
 */
bool vibe_pattern_enqueue_step_raw(uint32_t duration_ms, int32_t strength);

/**
 * @brief Queue a step of the next pattern at the default strength.
 *
 * @param duration_ms Duration, capped to 10 s.
 * @param on True to vibrate, false to pause.
 * @return True if queued, false while a pattern plays or the queue is full.
 */
bool vibe_pattern_enqueue_step(uint32_t duration_ms, bool on);

/**
 * @brief Queue a step of the next pattern at a share of the default strength.
 *
 * @param duration_ms Duration, capped to 10 s.
 * @param scale Percentage of the default strength, capped to 100; 0 pauses.
 * @return True if queued, false while a pattern plays or the queue is full.
 */
bool vibe_pattern_enqueue_step_scaled(uint32_t duration_ms, uint8_t scale);

/**
 * @brief Queue an effect in the next pattern.
 *
 * @param effect Effect.
 * @param scale Percentage of the default strength, capped to 100.
 * @return True if queued, false for an unknown effect, while a pattern plays or when the queue is
 * full.
 */
bool vibe_pattern_enqueue_effect(VibeEffect effect, uint8_t scale);

/**
 * @brief Vibrate at a strength for a time, from now.
 *
 * Takes over from the hold of the same owner without stopping the motor; never from a pattern,
 * queued or playing.
 *
 * @param duration_ms Duration, capped to 10 s.
 * @param scale Percentage of the default strength, capped to 100.
 */
void vibe_pattern_hold(uint32_t duration_ms, uint8_t scale);

/** @brief Play the queued pattern, unless one is already playing. */
void vibe_pattern_trigger_start(void);

/** @brief Stop the current pattern and drop queued steps, whatever their owner. */
void vibe_pattern_clear(void);

/** @brief Start recording when the motor runs. */
void vibe_history_start_collecting(void);

/** @brief Stop recording when the motor runs and drop the record. */
void vibe_history_stop_collecting(void);

/**
 * @brief Check whether the motor was running at a time.
 *
 * @param time_search Wall-clock time, in milliseconds.
 * @return True if a recorded vibration covers @p time_search.
 */
bool vibe_history_was_vibrating(uint64_t time_search);

/** @} */
