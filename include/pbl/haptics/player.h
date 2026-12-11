/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/haptics.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup haptics_player Haptics player
 * @ingroup subsys
 * @brief Plays patterns on a haptic actuator.
 *
 * A pattern is a list of steps: vibrate at an amplitude for a time, pause, or play a primitive.
 * The player times the steps and drives the actuator of the haptics class. A primitive the
 * actuator does not have is played as a short pulse instead.
 *
 * @code{.c}
 * static const struct pbl_haptics_step s_pattern[] = {
 *   PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_CLICK, 100),
 *   PBL_HAPTICS_STEP_PAUSE(100),
 *   PBL_HAPTICS_STEP_ON(50, 300),
 * };
 * static struct pbl_haptics_player s_player;
 *
 * pbl_haptics_player_init(&s_player, HAPTICS, nullptr);
 * pbl_haptics_player_play(&s_player, s_pattern, PBL_ARRAY_SIZE(s_pattern));
 * @endcode
 * @{
 */

/** @brief Kind of step. */
enum pbl_haptics_step_type {
  /** Vibrate at an amplitude for a time. */
  PBL_HAPTICS_STEP_TYPE_ON,
  /** Stay off for a time. */
  PBL_HAPTICS_STEP_TYPE_PAUSE,
  /** Play a primitive, for the time it takes. */
  PBL_HAPTICS_STEP_TYPE_PRIMITIVE,
};

/** @brief Step of a pattern. */
struct pbl_haptics_step {
  /** Kind of step, an enum pbl_haptics_step_type. */
  uint8_t type;
  /** Primitive to play, an enum pbl_haptics_primitive. */
  uint8_t primitive;
  /** Amplitude, or scale of the primitive, up to @ref PBL_HAPTICS_AMPLITUDE_MAX. */
  uint8_t amplitude;
  /** Time vibrating or paused, in milliseconds. */
  uint16_t duration_ms;
};

/**
 * @brief Step vibrating at an amplitude.
 *
 * @param _amplitude Amplitude, up to @ref PBL_HAPTICS_AMPLITUDE_MAX.
 * @param _duration_ms Time in milliseconds.
 */
#define PBL_HAPTICS_STEP_ON(_amplitude, _duration_ms) \
  {.type = PBL_HAPTICS_STEP_TYPE_ON, .amplitude = (_amplitude), .duration_ms = (_duration_ms)}

/**
 * @brief Step staying off.
 *
 * @param _duration_ms Time in milliseconds.
 */
#define PBL_HAPTICS_STEP_PAUSE(_duration_ms) \
  {.type = PBL_HAPTICS_STEP_TYPE_PAUSE, .duration_ms = (_duration_ms)}

/**
 * @brief Step playing a primitive.
 *
 * @param _primitive Primitive, an enum pbl_haptics_primitive.
 * @param _scale Amplitude of the primitive, 1 to @ref PBL_HAPTICS_AMPLITUDE_MAX.
 */
#define PBL_HAPTICS_STEP_PRIMITIVE(_primitive, _scale) \
  {.type = PBL_HAPTICS_STEP_TYPE_PRIMITIVE, .primitive = (_primitive), .amplitude = (_scale)}

struct pbl_haptics_player;

/**
 * @brief Callbacks of a player, run on the high priority system work queue while a pattern plays.
 *
 * They may call pbl_haptics_player_play(), and must not call pbl_haptics_player_stop().
 */
struct pbl_haptics_player_listener {
  /**
   * Optional. The actuator started, stopped or changed amplitude. @p amplitude is 0 when it
   * stopped, and the scale of a primitive while it plays.
   */
  void (*amplitude)(struct pbl_haptics_player *player, uint8_t amplitude);
  /** Optional. The pattern played to its end. */
  void (*done)(struct pbl_haptics_player *player);
};

/** @brief Player, owned by the code using it. Its members are private. */
struct pbl_haptics_player {
  /** @cond INTERNAL_HIDDEN */
  const struct pbl_haptics *haptics;
  const struct pbl_haptics_player_listener *listener;
  struct pbl_mutex lock;
  struct pbl_delayed_work work;
  const struct pbl_haptics_step *steps;
  size_t count;
  size_t next;
  uint64_t start_ms;
  uint64_t deadline_ms;
  uint8_t amplitude;
  bool playing;
  /** @endcond */
};

/**
 * @brief Initialize a player.
 *
 * @param[out] player Player.
 * @param haptics Actuator it plays on.
 * @param listener Callbacks, which must outlive the player, or NULL.
 */
void pbl_haptics_player_init(struct pbl_haptics_player *player, const struct pbl_haptics *haptics,
                             const struct pbl_haptics_player_listener *listener);

/**
 * @brief Play a pattern, replacing the one playing.
 *
 * The first step starts on the work queue right away.
 *
 * @param player Player.
 * @param steps Steps, which must stay valid until the pattern ends or is stopped.
 * @param count Number of steps.
 * @return 0, or -EINVAL if a step is not valid.
 */
int pbl_haptics_player_play(struct pbl_haptics_player *player, const struct pbl_haptics_step *steps,
                            size_t count);

/**
 * @brief Stop the pattern playing and turn the actuator off. Thread context only.
 *
 * The callbacks are not called. On return the steps are no longer used.
 *
 * @param player Player.
 */
void pbl_haptics_player_stop(struct pbl_haptics_player *player);

/**
 * @brief Check whether a pattern is playing.
 *
 * @param player Player.
 * @return true from pbl_haptics_player_play() until the pattern ends or is stopped.
 */
bool pbl_haptics_player_is_playing(struct pbl_haptics_player *player);

/** @} */
