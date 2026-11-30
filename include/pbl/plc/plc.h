/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup plc Packet loss concealment
 * @ingroup lib
 * @brief Makes up the speech of the packets a stream loses on its way.
 *
 * In place of what is lost goes the last period of the voice before it, repeated and turned down
 * little by little, to silence if the loss lasts. The joins are smoothed, the one with the first
 * samples that come after a loss too. Nothing is delayed: the samples that come go out as they
 * are, but for that join.
 *
 * @code{.c}
 * static struct pbl_plc s_plc;
 * static const struct pbl_plc_config s_config = {.rate = 16000U};
 *
 * pbl_plc_init(&s_plc, &s_config);
 * if (decoded) {
 *   pbl_plc_good(&s_plc, samples, count);
 * } else {
 *   pbl_plc_lost(&s_plc, samples, count);
 * }
 * @endcode
 * @{
 */

/** @brief Lowest sample rate, in Hz. */
#define PBL_PLC_RATE_MIN 8000U
/** @brief Highest sample rate, in Hz. */
#define PBL_PLC_RATE_MAX 16000U
/** @brief Longest rise, in samples. */
#define PBL_PLC_RISE_MAX 160U

/** @cond INTERNAL_HIDDEN */
// The pitch of a voice is looked for between these periods
#define PBL_PLC_PITCH_MIN_US 2500U
#define PBL_PLC_PITCH_MAX_US 15000U
// What is kept of the output: the longest period, and as much again to compare it with
#define PBL_PLC_HISTORY_MS  30U
#define PBL_PLC_HISTORY_MAX (PBL_PLC_HISTORY_MS * PBL_PLC_RATE_MAX / 1000U)
#define PBL_PLC_PITCH_MAX   (PBL_PLC_PITCH_MAX_US * (PBL_PLC_RATE_MAX / 1000U) / 1000U)
/** @endcond */

/** @brief What a concealment works with. */
struct pbl_plc_config {
  /** Sample rate, in Hz: @ref PBL_PLC_RATE_MIN to @ref PBL_PLC_RATE_MAX. */
  uint32_t rate;
  /**
   * Samples the concealment goes on for after a loss, before the samples that come fade in:
   * as many as a decoder that keeps state gets wrong after a loss. Up to
   * @ref PBL_PLC_RISE_MAX, 0 for samples that are right from the first.
   */
  size_t rise;
};

/** @brief Concealment of one stream. */
struct pbl_plc {
  /** @cond INTERNAL_HIDDEN */
  // The last samples that went out, the newest last
  int16_t history[PBL_PLC_HISTORY_MAX];
  size_t history_len;
  // The period repeated during a loss, its end made to lead back into its start
  float period[PBL_PLC_PITCH_MAX];
  size_t pitch;
  size_t pos;
  // How far the first sample repeated is from the last one that went out, to take up
  float step;
  // Samples concealed in a row, 0 when the last ones were good
  size_t lost;
  // Samples that came since the loss, while they are still joined to what was made up
  size_t joined;
  // In samples: bounds of the pitch, what periods are compared over, how long the concealment
  // goes on into the samples that come, length of a join, and when the turning down starts and
  // ends
  size_t pitch_min;
  size_t pitch_max;
  size_t window;
  size_t rise;
  size_t join;
  size_t hold;
  size_t fade;
  /** @endcond */
};

/**
 * @brief Initialize a concealment, with silence as its past.
 *
 * @param plc Concealment.
 * @param config What it works with.
 * @return 0, or @c -EINVAL for a rate or a rise out of bounds.
 */
int pbl_plc_init(struct pbl_plc *plc, const struct pbl_plc_config *config);

/**
 * @brief Take samples that came well.
 *
 * They are kept, to conceal a loss with. After a loss, the first of them are changed to join
 * what was made up: replaced by it for the rise, then faded in.
 *
 * @param plc Concealment.
 * @param samples Samples.
 * @param count Number of samples, any.
 */
void pbl_plc_good(struct pbl_plc *plc, int16_t *samples, size_t count);

/**
 * @brief Make up samples that did not come, from the ones before.
 *
 * @param plc Concealment.
 * @param samples Where to write the samples.
 * @param count Number of samples, any.
 */
void pbl_plc_lost(struct pbl_plc *plc, int16_t *samples, size_t count);

/** @} */
