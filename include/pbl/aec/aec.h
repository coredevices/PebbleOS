/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup aec Acoustic echo canceller
 * @ingroup lib
 * @brief Takes what a speaker plays out of what a microphone next to it captures.
 *
 * An adaptive filter learns how the samples given to the speaker, the reference, get to the
 * microphone, and takes its estimate of that echo out of the microphone. One filter adapts all
 * the time, also while someone talks, which misleads it; a second one does the work, and takes
 * over the first whenever that one does better for a while.
 *
 * The filter leaves some echo, and all of what the speaker distorts. That is turned down
 * frequency by frequency, where the echo the filter expects says there is more of it than of
 * anything else, so that someone talking over the echo still gets through. This delays the
 * microphone by @ref PBL_AEC_LATENCY samples.
 *
 * The echo of a sample gets to the microphone some time after the sample is given to the
 * speaker, the time the two streams hold it for, then lasts for a while. The filter spans that
 * while only, and gets the reference late by a little less than the time before.
 *
 * @code{.c}
 * static struct pbl_aec s_aec;
 * static const struct pbl_aec_config s_config = {.rate = 16000U, .delay_ms = 18U, .span_ms = 32U};
 *
 * pbl_aec_init(&s_aec, &s_config);
 * // played[i] went to the speaker at the instant mic[i] was captured
 * pbl_aec_process(&s_aec, played, mic, count);
 * @endcode
 * @{
 */

/** @brief Highest sample rate, in Hz. */
#define PBL_AEC_RATE_MAX 16000U
/** @brief Longest delay of the reference, in ms. */
#define PBL_AEC_DELAY_MAX_MS 32U
/** @brief Longest span of the filter, in ms. */
#define PBL_AEC_SPAN_MAX_MS 32U
/** @brief Delay of the microphone through the canceller, in samples. */
#define PBL_AEC_LATENCY 128U

/** @cond INTERNAL_HIDDEN */
#define PBL_AEC_TAPS_MAX  (PBL_AEC_SPAN_MAX_MS * PBL_AEC_RATE_MAX / 1000U)
#define PBL_AEC_DELAY_MAX (PBL_AEC_DELAY_MAX_MS * PBL_AEC_RATE_MAX / 1000U)
#define PBL_AEC_FRAME     PBL_AEC_LATENCY
#define PBL_AEC_HOP       (PBL_AEC_FRAME / 2U)
#define PBL_AEC_BINS      (PBL_AEC_FRAME / 2U + 1U)
/** @endcond */

/** @brief What a canceller works with. */
struct pbl_aec_config {
  /** Sample rate of both streams, in Hz: up to @ref PBL_AEC_RATE_MAX. */
  uint32_t rate;
  /**
   * How late the filter gets the reference, in ms: a little less than the time between a sample
   * being given to the speaker and the first of its echo being captured. Up to
   * @ref PBL_AEC_DELAY_MAX_MS.
   */
  uint32_t delay_ms;
  /**
   * How long the filter spans from there, in ms: the slack left in the delay and how long an
   * echo lasts. From 1 to @ref PBL_AEC_SPAN_MAX_MS.
   */
  uint32_t span_ms;
};

/** @brief Canceller of one microphone. */
struct pbl_aec {
  /** @cond INTERNAL_HIDDEN */
  size_t taps;
  float adapting[PBL_AEC_TAPS_MAX];
  float working[PBL_AEC_TAPS_MAX];
  // The last samples of the reference, twice over so that they are contiguous
  float x[2U * PBL_AEC_TAPS_MAX];
  size_t pos;
  float x_energy;
  // Energy of the current window: microphone, and what each filter leaves of it
  float mic_energy;
  float adapting_energy;
  float working_energy;
  size_t window;
  uint8_t better;
  bool learned;
  bool talking;
  bool bypass;
  // Samples of the reference on their way to the filter
  float delayed[PBL_AEC_DELAY_MAX];
  size_t delay;
  size_t delay_pos;
  float ref_prev;
  float mic_prev;
  float out_prev;
  // Smoothed power of the microphone, of what the filter leaves and of the output
  float mic_power;
  float filter_power;
  float out_power;
  // The last frame of what the filter leaves and of the echo it expects, and the output due
  float frame_err[PBL_AEC_FRAME];
  float frame_echo[PBL_AEC_FRAME];
  float overlap[PBL_AEC_HOP];
  float ready[PBL_AEC_HOP];
  size_t hop_pos;
  float err_power[PBL_AEC_BINS];
  float echo_power[PBL_AEC_BINS];
  float gains[PBL_AEC_BINS];
  float leak;
  // Working space and tables of the transform
  float re[PBL_AEC_FRAME];
  float im[PBL_AEC_FRAME];
  float echo_re[PBL_AEC_FRAME];
  float echo_im[PBL_AEC_FRAME];
  float taper[PBL_AEC_FRAME];
  float cos_table[PBL_AEC_FRAME / 2U];
  float sin_table[PBL_AEC_FRAME / 2U];
  /** @endcond */
};

/**
 * @brief Initialize a canceller, which has learned nothing.
 *
 * @param aec Canceller.
 * @param config What it works with.
 * @return 0, or @c -EINVAL for a rate, delay or span out of bounds.
 */
int pbl_aec_init(struct pbl_aec *aec, const struct pbl_aec_config *config);

/**
 * @brief Forget what was learned, as when the speaker or the microphone start again.
 *
 * @param aec Canceller, initialized.
 */
void pbl_aec_reset(struct pbl_aec *aec);

/**
 * @brief Take the echo of the reference out of the microphone, in place.
 *
 * @param aec Canceller.
 * @param ref Samples given to the speaker.
 * @param mic Samples of the microphone at the same instants, sample by sample. They come out
 *        @ref PBL_AEC_LATENCY samples late.
 * @param count Number of samples of each, any.
 */
void pbl_aec_process(struct pbl_aec *aec, const int16_t *ref, int16_t *mic, size_t count);

/**
 * @brief How much weaker the microphone comes out than it went in while the speaker plays.
 *
 * @param aec Canceller.
 * @return Attenuation over the last second or so, in dB; 0 before the speaker played.
 */
int pbl_aec_attenuation_db(const struct pbl_aec *aec);

/**
 * @brief The share of the attenuation the filter gives by itself.
 *
 * @param aec Canceller.
 * @return Attenuation over the last second or so, in dB.
 */
int pbl_aec_filter_attenuation_db(const struct pbl_aec *aec);

/**
 * @brief The delay of the strongest echo the filter has learned.
 *
 * @param aec Canceller.
 * @return Delay from the reference to the microphone, in samples. It tells how well the delay
 *         of the configuration fits: the echo should start early in the span.
 */
size_t pbl_aec_delay(const struct pbl_aec *aec);

/** @} */
