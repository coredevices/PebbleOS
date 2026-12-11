/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/aec/aec.h>

#include <pbl_test.h>

// A speaker next to a microphone: what is played comes back late, spread over a while, and a
// little distorted. Voices are made up: harmonics of a pitch that wanders, stronger around two
// frequencies as a vowel is, in syllables, one in four of them noise.

#define PI          3.14159265358979323846
#define RATE        8000U
#define MAX_SAMPLES (11U * 16000U)

// The echo starts this long after the sample is played, and lasts this long
#define PATH_DELAY_MS 25U
#define PATH_SPAN_MS  10U
#define PATH_MAX      (PATH_SPAN_MS * 16U)

struct voice {
  double pitch;
  double formants[2];
  double level;
  uint32_t seed;
};

static const struct voice s_far = {120.0, {500.0, 1700.0}, 6000.0, 1U};
static const struct voice s_talker = {210.0, {950.0, 2600.0}, 3000.0, 2U};

static const struct pbl_aec_config s_config = {.rate = RATE, .delay_ms = 18U, .span_ms = 32U};

static struct pbl_aec s_aec;
static int16_t s_ref[MAX_SAMPLES];
static int16_t s_near[MAX_SAMPLES];
static int16_t s_mic[MAX_SAMPLES];
static int16_t s_out[MAX_SAMPLES];
static int16_t s_out_other[MAX_SAMPLES];
static uint32_t s_seed;

static double prv_rand(void) {
  s_seed = s_seed * 1664525U + 1013904223U;
  return (double)(s_seed >> 8) / (double)(1U << 24) * 2.0 - 1.0;
}

static void prv_voice(const struct voice *voice, int16_t *out, size_t from, size_t to,
                      uint32_t rate) {
  const size_t syllable = rate / 4U;
  double phase = 0.0;
  double noise = 0.0;

  s_seed = voice->seed;
  for (size_t n = from; n < to; n++) {
    const size_t pos = (n - from) % syllable;
    const double t = (double)(n - from) / rate;
    const double f0 =
        voice->pitch * (1.0 + 0.15 * sin(2.0 * PI * 0.7 * t) + 0.02 * sin(2.0 * PI * 5.0 * t));
    // Three quarters of a syllable sound, rising and falling
    const double shape = pos < 3U * syllable / 4U ? sin(PI * (double)pos / (0.75 * syllable)) : 0.0;
    double sample = 0.0;

    phase += 2.0 * PI * f0 / rate;
    noise += 0.4 * (prv_rand() - noise);
    if (((n - from) / syllable) % 4U == 3U) {
      sample = 2.0 * noise;
    } else {
      for (unsigned int k = 1U; k * f0 < 0.45 * rate && k <= 20U; k++) {
        const double f = k * f0;
        const double gain = 1.0 / (1.0 + pow((f - voice->formants[0]) / 300.0, 2.0)) +
                            0.5 / (1.0 + pow((f - voice->formants[1]) / 400.0, 2.0)) + 0.05;

        sample += gain * sin(k * phase + 0.3 * k * k);
      }
      sample *= 0.4;
    }

    out[n] = (int16_t)(voice->level * shape * sample);
  }
}

// What the microphone captures over a while: the echo of the reference through a path, the near
// end and a little noise
static void prv_capture_path(size_t from, size_t to, uint32_t rate, uint32_t delay_ms,
                             bool distorts, uint32_t seed) {
  const size_t delay = delay_ms * rate / 1000U;
  const size_t span = PATH_SPAN_MS * rate / 1000U;
  double path[PATH_MAX];

  s_seed = seed;
  for (size_t i = 0U; i < span; i++) {
    path[i] = 0.5 * exp(-(double)i * 8000.0 / (15.0 * rate)) * prv_rand();
  }

  for (size_t n = from; n < to; n++) {
    double echo = 0.0;

    for (size_t i = 0U; i < span && delay + i <= n; i++) {
      double x = s_ref[n - delay - i];

      // A tenth less at a quarter of full scale
      if (distorts) {
        x -= 2e-9 * x * x * x;
      }
      echo += path[i] * x;
    }

    s_mic[n] = (int16_t)lround(echo + s_near[n] + 2.0 * prv_rand());
  }
}

static void prv_capture(size_t count, uint32_t rate, uint32_t delay_ms, bool distorts) {
  prv_capture_path(0U, count, rate, delay_ms, distorts, 3U);
}

static void prv_run(int16_t *out, size_t count, size_t packet) {
  memcpy(out, s_mic, count * sizeof(out[0]));
  for (size_t n = 0U; n < count; n += packet) {
    pbl_aec_process(&s_aec, &s_ref[n], &out[n], (count - n < packet) ? count - n : packet);
  }
}

static double prv_power(const int16_t *x, size_t from, size_t to) {
  double sum = 1e-9;

  for (size_t n = from; n < to; n++) {
    sum += (double)x[n] * x[n];
  }

  return sum / (double)(to - from);
}

// How much weaker the output is than the microphone, in dB, the output taken as late as it is
static double prv_attenuation(size_t from, size_t to) {
  return 10.0 * log10(prv_power(s_mic, from, to) /
                      prv_power(s_out, from + PBL_AEC_LATENCY, to + PBL_AEC_LATENCY));
}

// How much of the near end the output has, and how strong the rest of it is next to the near
// end, both in dB
static void prv_split(size_t from, size_t to, double *kept, double *rest) {
  double cross = 0.0;
  double near = 1e-9;
  double out = 0.0;
  double gain;

  for (size_t n = from; n < to; n++) {
    const double sample = s_out[n + PBL_AEC_LATENCY];

    cross += sample * s_near[n];
    near += (double)s_near[n] * s_near[n];
    out += sample * sample;
  }

  gain = cross / near;
  *kept = 20.0 * log10(fabs(gain) + 1e-9);
  *rest = 10.0 * log10((out - gain * gain * near) / near + 1e-9);
}

PBL_TEST_SETUP(aec) {
  memset(s_ref, 0, sizeof(s_ref));
  memset(s_near, 0, sizeof(s_near));
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &s_config), 0);
}

PBL_TEST_TEARDOWN(aec) {
}

PBL_TEST(aec, rejects_configurations_out_of_bounds) {
  struct pbl_aec_config config = s_config;

  config.rate = PBL_AEC_RATE_MAX + 1U;
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), -EINVAL);
  config.rate = 0U;
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), -EINVAL);

  config = s_config;
  config.span_ms = 0U;
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), -EINVAL);
  config.span_ms = PBL_AEC_SPAN_MAX_MS + 1U;
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), -EINVAL);

  config = s_config;
  config.delay_ms = PBL_AEC_DELAY_MAX_MS + 1U;
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), -EINVAL);

  config.rate = PBL_AEC_RATE_MAX;
  config.delay_ms = PBL_AEC_DELAY_MAX_MS;
  config.span_ms = PBL_AEC_SPAN_MAX_MS;
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), 0);
}

PBL_TEST(aec, single_talk) {
  const size_t count = 8U * RATE;

  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, false);
  prv_run(s_out, count, 60U);

  // Little at first, most of the echo once learned: 36 dB as this was written
  pbl_test_assert(prv_attenuation(0U, RATE) < 20.0);
  pbl_test_assert(prv_attenuation(6U * RATE, count - PBL_AEC_LATENCY) > 28.0);

  pbl_test_assert(pbl_aec_attenuation_db(&s_aec) > 28);
  pbl_test_assert(pbl_aec_filter_attenuation_db(&s_aec) > 30);
  // The strongest echo is among the first of the path
  pbl_test_assert(pbl_aec_delay(&s_aec) >= PATH_DELAY_MS * RATE / 1000U);
  pbl_test_assert(pbl_aec_delay(&s_aec) < (PATH_DELAY_MS + PATH_SPAN_MS / 2U) * RATE / 1000U);
}

PBL_TEST(aec, single_talk_distorted) {
  const size_t count = 8U * RATE;

  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  prv_run(s_out, count, 60U);

  // 34 dB as this was written
  pbl_test_assert(prv_attenuation(6U * RATE, count - PBL_AEC_LATENCY) > 26.0);

  // The filter cannot take out what is distorted: the rest is the work of what follows it
  pbl_test_assert(pbl_aec_filter_attenuation_db(&s_aec) > 12);
  pbl_test_assert(pbl_aec_attenuation_db(&s_aec) > pbl_aec_filter_attenuation_db(&s_aec) + 6);
}

PBL_TEST(aec, near_end_alone) {
  const size_t count = 2U * RATE;

  prv_voice(&s_talker, s_near, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  prv_run(s_out, count, 60U);

  // As it went in, late, but for the rounding
  for (size_t n = 0U; n < PBL_AEC_LATENCY; n++) {
    pbl_test_assert_eq(s_out[n], 0);
  }
  for (size_t n = 0U; n + PBL_AEC_LATENCY < count; n++) {
    pbl_test_assert(abs(s_out[n + PBL_AEC_LATENCY] - s_mic[n]) <= 2);
  }
  pbl_test_assert_eq(pbl_aec_attenuation_db(&s_aec), 0);
  pbl_test_assert_eq(pbl_aec_filter_attenuation_db(&s_aec), 0);
}

PBL_TEST(aec, near_end_after_echo) {
  const size_t far_end = 5U * RATE;
  const size_t near_start = far_end + RATE / 2U;
  const size_t count = near_start + 2U * RATE;
  double kept;
  double rest;

  prv_voice(&s_far, s_ref, 0U, far_end, RATE);
  prv_voice(&s_talker, s_near, near_start, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  prv_run(s_out, count, 60U);

  // Once the speaker is silent, what was learned takes nothing out
  prv_split(near_start, count - PBL_AEC_LATENCY, &kept, &rest);
  pbl_test_assert(fabs(kept) < 0.1);
  pbl_test_assert(rest < -40.0);
}

PBL_TEST(aec, double_talk) {
  const struct voice far = {s_far.pitch, {s_far.formants[0], s_far.formants[1]}, 3000.0, 1U};
  const size_t both_start = 6U * RATE;
  const size_t both_end = 9U * RATE;
  const size_t count = 11U * RATE;
  double echo;
  double kept;
  double rest;

  // The echo by itself, to know how strong it is: about as strong as the near end
  prv_voice(&far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  echo = 10.0 * log10(prv_power(s_mic, both_start, both_end));

  prv_voice(&s_talker, s_near, both_start, both_end, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  echo -= 10.0 * log10(prv_power(s_near, both_start, both_end));
  pbl_test_assert(fabs(echo) < 3.0);

  prv_run(s_out, count, 60U);
  prv_split(both_start, both_end, &kept, &rest);

  // The near end gets through, weaker: 4.5 dB as this was written. What else is left is 9 dB
  // weaker than the echo was
  pbl_test_assert(kept > -8.0);
  pbl_test_assert(kept < 1.0);
  pbl_test_assert(rest < echo - 5.0);

  // What was learned is still there once the near end stops
  pbl_test_assert(prv_attenuation(both_end + RATE / 2U, count - PBL_AEC_LATENCY) > 26.0);
}

PBL_TEST(aec, wideband) {
  const struct pbl_aec_config config = {.rate = 16000U, .delay_ms = 18U, .span_ms = 32U};
  const size_t count = 6U * 16000U;

  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), 0);
  prv_voice(&s_far, s_ref, 0U, count, 16000U);
  prv_capture(count, 16000U, PATH_DELAY_MS, true);
  prv_run(s_out, count, 120U);

  // 42 dB as this was written
  pbl_test_assert(prv_attenuation(4U * 16000U, count - PBL_AEC_LATENCY) > 30.0);
  pbl_test_assert(pbl_aec_delay(&s_aec) >= PATH_DELAY_MS * 16U);
  pbl_test_assert(pbl_aec_delay(&s_aec) < (PATH_DELAY_MS + PATH_SPAN_MS / 2U) * 16U);
}

PBL_TEST(aec, no_delay) {
  const struct pbl_aec_config config = {.rate = RATE, .delay_ms = 0U, .span_ms = 16U};
  const size_t count = 6U * RATE;

  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), 0);
  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, 2U, true);
  prv_run(s_out, count, 60U);

  pbl_test_assert(prv_attenuation(4U * RATE, count - PBL_AEC_LATENCY) > 26.0);
  pbl_test_assert(pbl_aec_delay(&s_aec) >= 2U * RATE / 1000U);
  pbl_test_assert(pbl_aec_delay(&s_aec) < (2U + PATH_SPAN_MS / 2U) * RATE / 1000U);
}

PBL_TEST(aec, echo_out_of_the_span) {
  const struct pbl_aec_config config = {.rate = RATE, .delay_ms = 0U, .span_ms = 16U};
  const size_t count = 6U * RATE;

  // The filter ends before the echo starts: nothing to learn, and nothing made worse
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), 0);
  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, false);
  prv_run(s_out, count, 60U);

  pbl_test_assert(prv_attenuation(4U * RATE, count - PBL_AEC_LATENCY) < 10.0);
  pbl_test_assert(prv_attenuation(4U * RATE, count - PBL_AEC_LATENCY) > -1.0);
}

PBL_TEST(aec, reset_forgets) {
  const size_t count = 3U * RATE;

  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  prv_run(s_out_other, count, 60U);
  pbl_test_assert(pbl_aec_attenuation_db(&s_aec) > 20);

  pbl_aec_reset(&s_aec);
  pbl_test_assert_eq(pbl_aec_attenuation_db(&s_aec), 0);
  pbl_test_assert_eq(pbl_aec_filter_attenuation_db(&s_aec), 0);

  // The same again, from nothing
  prv_run(s_out, count, 60U);
  pbl_test_assert_eq(memcmp(s_out, s_out_other, count * sizeof(s_out[0])), 0);
}

PBL_TEST(aec, any_number_of_samples) {
  static const size_t packets[] = {1U, 7U, 64U, 160U, 1000U};
  const size_t count = 2U * RATE;

  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture(count, RATE, PATH_DELAY_MS, true);
  prv_run(s_out_other, count, 60U);

  for (size_t i = 0U; i < sizeof(packets) / sizeof(packets[0]); i++) {
    pbl_aec_reset(&s_aec);
    prv_run(s_out, count, packets[i]);
    pbl_test_assert_eq(memcmp(s_out, s_out_other, count * sizeof(s_out[0])), 0);
  }
}

PBL_TEST(aec, a_change_of_path_is_learned) {
  const size_t change = 6U * RATE;
  const size_t count = 10U * RATE;

  // Another echo from then on, as with a hand over the speaker
  prv_voice(&s_far, s_ref, 0U, count, RATE);
  prv_capture_path(0U, change, RATE, PATH_DELAY_MS, true, 3U);
  prv_capture_path(change, count, RATE, PATH_DELAY_MS - 4U, true, 7U);
  prv_run(s_out, count, 60U);

  // The echo gets through at first, and is taken out again two seconds later: 27 dB as this
  // was written
  pbl_test_assert(prv_attenuation(change - RATE, change) > 26.0);
  pbl_test_assert(prv_attenuation(change, change + RATE / 2U) < 10.0);
  pbl_test_assert(prv_attenuation(change + 2U * RATE, count - PBL_AEC_LATENCY) > 20.0);
}

PBL_TEST(aec, a_loud_speaker_gone_silent_is_silent) {
  const struct pbl_aec_config config = {.rate = 16000U, .delay_ms = 0U, .span_ms = 4U};
  const size_t loud = 9U * 16000U;
  const size_t count = 11U * 16000U;
  int before;

  // Noise near full scale for a while, and its echo
  pbl_test_assert_eq(pbl_aec_init(&s_aec, &config), 0);
  s_seed = 5U;
  for (size_t n = 0U; n < loud; n++) {
    s_ref[n] = (int16_t)(30000.0 * prv_rand());
  }
  for (size_t n = 16U; n < loud; n++) {
    s_mic[n] = (int16_t)(s_ref[n - 16U] / 4);
  }
  for (size_t n = 0U; n < loud; n += 120U) {
    pbl_aec_process(&s_aec, &s_ref[n], &s_mic[n], 120U);
  }
  before = pbl_aec_attenuation_db(&s_aec);
  pbl_test_assert(before > 20);

  // Then someone at the device, alone: the figures of the echo stay what they were
  prv_voice(&s_talker, s_mic, loud, count, 16000U);
  for (size_t n = loud; n < count; n += 120U) {
    pbl_aec_process(&s_aec, &s_ref[n], &s_mic[n], (count - n < 120U) ? count - n : 120U);
  }
  pbl_test_assert_eq(pbl_aec_attenuation_db(&s_aec), before);
}
