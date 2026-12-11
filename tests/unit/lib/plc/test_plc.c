/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/plc/plc.h>

#include <pbl_test.h>

// A voice is made up: harmonics of a pitch that wanders, stronger around two frequencies as a
// vowel is, whose level rises and falls

#define PI          3.14159265358979323846
#define MAX_SAMPLES (4U * 16000U)

static struct pbl_plc s_plc;
static int16_t s_voice[MAX_SAMPLES];
static int16_t s_out[MAX_SAMPLES];
static bool s_lost[MAX_SAMPLES];
static uint32_t s_seed;
static int16_t s_lost_ref[120];

static int prv_init(uint32_t rate) {
  return pbl_plc_init(&s_plc, &(struct pbl_plc_config){.rate = rate});
}

static uint32_t prv_rand(uint32_t bound) {
  s_seed = s_seed * 1664525U + 1013904223U;
  return (s_seed >> 8) % bound;
}

static void prv_voice(size_t count, uint32_t rate) {
  double phase = 0.0;

  for (size_t n = 0U; n < count; n++) {
    const double t = (double)n / rate;
    const double f0 =
        140.0 * (1.0 + 0.2 * sin(2.0 * PI * 0.6 * t) + 0.02 * sin(2.0 * PI * 5.0 * t));
    const double level = 5000.0 * (0.65 + 0.35 * sin(2.0 * PI * 2.5 * t));
    double sample = 0.0;

    phase += 2.0 * PI * f0 / rate;
    for (unsigned int k = 1U; k * f0 < 0.45 * rate && k <= 20U; k++) {
      const double f = k * f0;
      const double gain = 1.0 / (1.0 + pow((f - 600.0) / 300.0, 2.0)) +
                          0.25 / (1.0 + pow((f - 1500.0) / 400.0, 2.0)) + 0.02;

      sample += gain * sin(k * phase + 0.3 * k * k);
    }

    s_voice[n] = (int16_t)(0.4 * level * sample);
  }
}

// The voice in packets, the ones marked lost concealed, or silenced
static void prv_run(size_t count, size_t packet, bool conceal) {
  memcpy(s_out, s_voice, count * sizeof(s_out[0]));
  for (size_t n = 0U; n + packet <= count; n += packet) {
    if (!s_lost[n / packet]) {
      if (conceal) {
        pbl_plc_good(&s_plc, &s_out[n], packet);
      }
    } else if (conceal) {
      pbl_plc_lost(&s_plc, &s_out[n], packet);
    } else {
      memset(&s_out[n], 0, packet * sizeof(s_out[0]));
    }
  }
}

// Over the packets lost: how far their level is from what it should be, in dB. Where a loss
// starts or ends: how far the output steps from a sample to the next, in steps of the voice
static void prv_score(size_t count, size_t packet, double *level, double *step) {
  double level_sum = 0.0;
  double jump = 0.0;
  double power = 0.0;
  size_t junctions = 0U;
  size_t losses = 0U;

  for (size_t n = 1U; n < count; n++) {
    const double diff = (double)s_voice[n] - s_voice[n - 1U];

    power += diff * diff;
  }

  for (size_t n = packet; n + packet <= count; n += packet) {
    const size_t index = n / packet;

    if (s_lost[index]) {
      double voice = 1.0;
      double out = 1.0;

      for (size_t i = 0U; i < packet; i++) {
        voice += (double)s_voice[n + i] * s_voice[n + i];
        out += (double)s_out[n + i] * s_out[n + i];
      }
      level_sum += fabs(10.0 * log10(out / voice));
      losses++;
    }
    if (s_lost[index] != s_lost[index - 1U]) {
      const double diff = (double)s_out[n] - s_out[n - 1U];

      jump += diff * diff;
      junctions++;
    }
  }

  *level = level_sum / (double)losses;
  *step = sqrt(jump / (double)junctions) / sqrt(power / (double)count);
}

static void prv_lose(size_t packets, uint32_t percent, size_t burst) {
  memset(s_lost, 0, sizeof(s_lost));
  s_seed = 12345U;
  for (size_t i = 8U; i + burst < packets; i++) {
    if (prv_rand(100U) < percent) {
      for (size_t b = 0U; b < burst; b++) {
        s_lost[i + b] = true;
      }
      i += burst;
    }
  }
}

PBL_TEST_SETUP(plc) {
  pbl_test_assert_eq(prv_init(16000U), 0);
}

PBL_TEST_TEARDOWN(plc) {
}

struct stream {
  uint32_t rate;
  size_t packet;
};

// A packet in twenty lost; scores of the concealment, and of silence in place of what is lost
static void prv_lossy(const struct stream *stream, double *level, double *step,
                      double *silence_level, double *silence_step) {
  const size_t count = 4U * stream->rate;

  pbl_test_assert_eq(prv_init(stream->rate), 0);
  prv_voice(count, stream->rate);
  prv_lose(count / stream->packet, 5U, 1U);

  prv_run(count, stream->packet, true);
  prv_score(count, stream->packet, level, step);
  prv_run(count, stream->packet, false);
  prv_score(count, stream->packet, silence_level, silence_step);
}

PBL_TEST(plc, rejects_other_rates) {
  pbl_test_assert_eq(prv_init(0U), -EINVAL);
  pbl_test_assert_eq(prv_init(PBL_PLC_RATE_MIN - 1U), -EINVAL);
  pbl_test_assert_eq(prv_init(PBL_PLC_RATE_MAX + 1U), -EINVAL);
  pbl_test_assert_eq(prv_init(PBL_PLC_RATE_MIN), 0);
  pbl_test_assert_eq(prv_init(11025U), 0);
  pbl_test_assert_eq(prv_init(PBL_PLC_RATE_MAX), 0);
}

PBL_TEST(plc, good_samples_go_out_as_they_are) {
  const size_t count = 16000U;

  prv_voice(count, 16000U);
  memset(s_lost, 0, sizeof(s_lost));
  prv_run(count, 120U, true);

  pbl_test_assert_eq(memcmp(s_out, s_voice, count * sizeof(s_out[0])), 0);
}

PBL_TEST(plc, conceals_wideband) {
  const struct stream stream = {16000U, 120U};
  double level, step, silence_level, silence_step;

  prv_lossy(&stream, &level, &step, &silence_level, &silence_step);

  // 0.4 dB and 1.2 steps as this was written, against 86 dB and 2.5 steps
  pbl_test_assert(level < 3.0);
  pbl_test_assert(step < 1.5);
  pbl_test_assert(silence_level > 40.0);
  pbl_test_assert(silence_step > step);
}

PBL_TEST(plc, conceals_narrowband) {
  const struct stream stream = {8000U, 60U};
  double level, step, silence_level, silence_step;

  prv_lossy(&stream, &level, &step, &silence_level, &silence_step);

  pbl_test_assert(level < 3.0);
  pbl_test_assert(step < 1.5);
  pbl_test_assert(silence_level > 40.0);
  pbl_test_assert(silence_step > step);
}

PBL_TEST(plc, conceals_packets_of_any_size) {
  static const struct stream streams[] = {
    {8000U, 24U}, {8000U, 30U}, {8000U, 77U}, {8000U, 180U}, {16000U, 60U}, {16000U, 500U},
  };

  for (size_t i = 0U; i < sizeof(streams) / sizeof(streams[0]); i++) {
    double level, step, silence_level, silence_step;

    prv_lossy(&streams[i], &level, &step, &silence_level, &silence_step);

    pbl_test_assert(level < 3.0);
    pbl_test_assert(step < 1.5);
    pbl_test_assert(silence_step > step);
  }
}

PBL_TEST(plc, a_loss_is_the_same_in_pieces_of_any_size) {
  static const size_t pieces[] = {1U, 7U, 120U, 241U};
  const size_t start = 8000U;
  const size_t lost = 482U;
  int16_t whole[482];

  prv_voice(16000U, 16000U);
  memcpy(s_out, s_voice, start * sizeof(s_out[0]));
  pbl_plc_good(&s_plc, s_out, start);
  pbl_plc_lost(&s_plc, whole, lost);

  for (size_t i = 0U; i < sizeof(pieces) / sizeof(pieces[0]); i++) {
    pbl_test_assert_eq(prv_init(16000U), 0);
    // The good samples in pieces too
    for (size_t n = 0U; n < start; n += pieces[i]) {
      pbl_plc_good(&s_plc, &s_out[n], (start - n < pieces[i]) ? start - n : pieces[i]);
    }
    for (size_t n = 0U; n < lost; n += pieces[i]) {
      pbl_plc_lost(&s_plc, &s_out[start + n], (lost - n < pieces[i]) ? lost - n : pieces[i]);
    }
    pbl_test_assert_eq(memcmp(&s_out[start], whole, sizeof(whole)), 0);
  }
}

static double prv_rms(const int16_t *samples, size_t count) {
  double sum = 0.0;

  for (size_t i = 0U; i < count; i++) {
    sum += (double)samples[i] * samples[i];
  }

  return sqrt(sum / (double)count);
}

PBL_TEST(plc, a_long_loss_fades_to_silence) {
  static const uint32_t rates[] = {8000U, 16000U};

  for (size_t r = 0U; r < sizeof(rates) / sizeof(rates[0]); r++) {
    const size_t ms = rates[r] / 1000U;
    const size_t start = rates[r] / 2U;
    const int16_t *lost = &s_out[start];
    double before;

    pbl_test_assert_eq(prv_init(rates[r]), 0);
    prv_voice(rates[r], rates[r]);
    memcpy(s_out, s_voice, start * sizeof(s_out[0]));
    pbl_plc_good(&s_plc, s_out, start);
    before = prv_rms(&s_out[start - 20U * ms], 20U * ms);

    for (size_t n = 0U; n < 100U * ms; n += 15U * ms / 2U) {
      pbl_plc_lost(&s_plc, &s_out[start + n], 15U * ms / 2U);
    }

    // As loud as the voice was for 10 ms, then weaker and weaker, and nothing from 60 ms on
    pbl_test_assert(fabs(20.0 * log10(prv_rms(lost, 10U * ms) / before)) < 3.0);
    pbl_test_assert(prv_rms(&lost[20U * ms], 10U * ms) < 0.9 * prv_rms(lost, 10U * ms));
    pbl_test_assert(prv_rms(&lost[30U * ms], 10U * ms) < 0.8 * prv_rms(&lost[20U * ms], 10U * ms));
    pbl_test_assert(prv_rms(&lost[40U * ms], 10U * ms) < 0.8 * prv_rms(&lost[30U * ms], 10U * ms));
    pbl_test_assert(prv_rms(&lost[50U * ms], 10U * ms) < 0.6 * prv_rms(&lost[40U * ms], 10U * ms));
    pbl_test_assert(prv_rms(&lost[50U * ms], 10U * ms) > 0.0);
    for (size_t n = 60U * ms; n < 100U * ms; n++) {
      pbl_test_assert_eq(lost[n], 0);
    }

    // What comes after fades in from that silence, over 2.5 ms
    memcpy(s_out, &s_voice[start], 10U * ms * sizeof(s_out[0]));
    pbl_plc_good(&s_plc, s_out, 10U * ms);
    pbl_test_assert(abs(s_out[0]) <= abs(s_voice[start]) / 10 + 1);
    for (size_t n = 0U; n < 5U * ms / 2U; n++) {
      pbl_test_assert(abs(s_out[n]) <= abs(s_voice[start + n]));
    }
    pbl_test_assert_eq(memcmp(&s_out[5U * ms / 2U], &s_voice[start + 5U * ms / 2U],
                              (10U * ms - 5U * ms / 2U) * sizeof(s_out[0])),
                       0);
  }
}

PBL_TEST(plc, what_comes_after_a_loss_is_joined) {
  const size_t packet = 120U;
  const size_t start = 8040U;
  const size_t join = 40U;
  double natural = 0.0;

  prv_voice(16000U, 16000U);
  for (size_t n = 1U; n < 16000U; n++) {
    natural = fmax(natural, fabs((double)s_voice[n] - s_voice[n - 1U]));
  }

  memcpy(s_out, s_voice, 16000U * sizeof(s_out[0]));
  pbl_plc_good(&s_plc, s_out, start);
  pbl_plc_lost(&s_plc, &s_out[start], packet);
  pbl_plc_good(&s_plc, &s_out[start + packet], packet);

  // No step bigger than the voice has, into the loss, through it and out of it
  for (size_t n = start; n < start + 2U * packet; n++) {
    pbl_test_assert(fabs((double)s_out[n] - s_out[n - 1U]) < 1.2 * natural);
  }

  // The first 2.5 ms are changed, on their way from what was made up; the rest is not
  pbl_test_assert(
      memcmp(&s_out[start + packet], &s_voice[start + packet], join * sizeof(s_out[0])) != 0);
  pbl_test_assert_eq(memcmp(&s_out[start + packet + join], &s_voice[start + packet + join],
                            (packet - join) * sizeof(s_out[0])),
                     0);
}

PBL_TEST(plc, a_rise_out_of_bounds_is_rejected) {
  const struct pbl_plc_config config = {.rate = 16000U, .rise = PBL_PLC_RISE_MAX + 1U};

  pbl_test_assert_eq(pbl_plc_init(&s_plc, &config), -EINVAL);
}

// A decoder gets the first samples after a loss wrong: they are kept out for the rise
PBL_TEST(plc, what_is_wrong_after_a_loss_is_kept_out) {
  const struct pbl_plc_config config = {.rate = 16000U, .rise = 36U};
  const size_t packet = 120U;
  const size_t start = 8040U;
  const size_t join = 40U;
  int16_t made_up[36];
  double natural = 0.0;

  prv_voice(16000U, 16000U);
  for (size_t n = 1U; n < 16000U; n++) {
    natural = fmax(natural, fabs((double)s_voice[n] - s_voice[n - 1U]));
  }

  // What the concealment goes on with, had the loss lasted
  pbl_test_assert_eq(pbl_plc_init(&s_plc, &config), 0);
  memcpy(s_out, s_voice, 16000U * sizeof(s_out[0]));
  pbl_plc_good(&s_plc, s_out, start);
  pbl_plc_lost(&s_plc, &s_out[start], packet);
  pbl_plc_lost(&s_plc, made_up, config.rise);

  pbl_test_assert_eq(pbl_plc_init(&s_plc, &config), 0);
  memcpy(s_out, s_voice, 16000U * sizeof(s_out[0]));
  pbl_plc_good(&s_plc, s_out, start);
  pbl_plc_lost(&s_plc, &s_out[start], packet);
  // The samples the decoder got wrong are far off
  for (size_t n = 0U; n < config.rise; n++) {
    s_out[start + packet + n] = (n % 2U == 0U) ? INT16_MAX : INT16_MIN;
  }
  pbl_plc_good(&s_plc, &s_out[start + packet], packet);

  // None of them gets through, and no step is bigger than the voice has
  pbl_test_assert_eq(memcmp(&s_out[start + packet], made_up, sizeof(made_up)), 0);
  for (size_t n = start; n < start + 2U * packet; n++) {
    pbl_test_assert(fabs((double)s_out[n] - s_out[n - 1U]) < 1.2 * natural);
  }

  // The join follows the rise; the rest is as it came
  pbl_test_assert(memcmp(&s_out[start + packet + config.rise],
                         &s_voice[start + packet + config.rise], join * sizeof(s_out[0])) != 0);
  pbl_test_assert_eq(memcmp(&s_out[start + packet + config.rise + join],
                            &s_voice[start + packet + config.rise + join],
                            (packet - config.rise - join) * sizeof(s_out[0])),
                     0);
}

PBL_TEST(plc, a_rise_is_the_same_in_pieces_of_any_size) {
  static const size_t pieces[] = {1U, 7U, 30U, 120U};
  const struct pbl_plc_config config = {.rate = 16000U, .rise = 36U};
  const size_t packet = 120U;
  const size_t start = 8040U;

  prv_voice(16000U, 16000U);
  for (size_t p = 0U; p < sizeof(pieces) / sizeof(pieces[0]); p++) {
    pbl_test_assert_eq(pbl_plc_init(&s_plc, &config), 0);
    memcpy(s_out, s_voice, 16000U * sizeof(s_out[0]));
    pbl_plc_good(&s_plc, s_out, start);
    pbl_plc_lost(&s_plc, &s_out[start], packet);
    for (size_t n = 0U; n < packet; n += pieces[p]) {
      const size_t count = pieces[p] < packet - n ? pieces[p] : packet - n;

      pbl_plc_good(&s_plc, &s_out[start + packet + n], count);
    }

    if (p == 0U) {
      memcpy(s_lost_ref, &s_out[start + packet], packet * sizeof(s_out[0]));
    } else {
      pbl_test_assert_eq(memcmp(s_lost_ref, &s_out[start + packet], packet * sizeof(s_out[0])), 0);
    }
  }
}

PBL_TEST(plc, a_loss_with_nothing_before_is_silence) {
  int16_t samples[120];

  memset(samples, 0x55, sizeof(samples));
  pbl_plc_lost(&s_plc, samples, 120U);
  for (size_t n = 0U; n < 120U; n++) {
    pbl_test_assert_eq(samples[n], 0);
  }

  // Also after silence
  memset(samples, 0, sizeof(samples));
  pbl_plc_good(&s_plc, samples, 120U);
  memset(samples, 0x55, sizeof(samples));
  pbl_plc_lost(&s_plc, samples, 120U);
  for (size_t n = 0U; n < 120U; n++) {
    pbl_test_assert_eq(samples[n], 0);
  }
}

PBL_TEST(plc, any_sizes_in_any_order) {
  static const uint32_t rates[] = {8000U, 11025U, 16000U};
  int16_t *samples;

  s_seed = 99U;
  for (size_t r = 0U; r < sizeof(rates) / sizeof(rates[0]); r++) {
    pbl_test_assert_eq(prv_init(rates[r]), 0);
    prv_voice(rates[r], rates[r]);

    for (size_t n = 0U; n + 600U < rates[r];) {
      const size_t count = prv_rand(4U) == 0U ? 1U + prv_rand(600U) : 1U + prv_rand(40U);

      // A copy of the exact size, for a write past its end to be caught
      samples = malloc(count * sizeof(samples[0]));
      memcpy(samples, &s_voice[n], count * sizeof(samples[0]));
      if (prv_rand(3U) == 0U) {
        pbl_plc_lost(&s_plc, samples, count);
      } else {
        pbl_plc_good(&s_plc, samples, count);
      }
      free(samples);
      n += count;
    }
  }
}
