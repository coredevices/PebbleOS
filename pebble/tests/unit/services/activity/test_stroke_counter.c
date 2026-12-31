/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <math.h>
#include <stdlib.h>

#include <pbl/util/math.h>

#include <pbl_test.h>
#include <pebble/services/activity/stroke_counter.h>

#ifndef M_PI
// M_PI doesn't exist in Linux
#define M_PI 3.14159265358979323846
#endif

#define RATE_HZ 25

// Swims recorded in a pool, in support/fixtures/activity/swim_samples
const AccelRawData *swim_sample_backstroke(int *len);
const AccelRawData *swim_sample_backstroke_2(int *len);
const AccelRawData *swim_sample_breaststroke(int *len);
const AccelRawData *swim_sample_butterfly(int *len);
const AccelRawData *swim_sample_butterfly_2(int *len);
const AccelRawData *swim_sample_freestyle(int *len);
const AccelRawData *swim_sample_freestyle_shaking(int *len);
const AccelRawData *swim_sample_out_of_the_pool(int *len);

static StrokeCounter s_counter;
static uint32_t s_strokes;
static uint32_t s_noise;

static int prv_noise(int amplitude) {
  s_noise = s_noise * 1103515245 + 12345;
  return (int)((s_noise >> 16) % (2 * amplitude + 1)) - amplitude;
}

// An arm cycle swings gravity across two axes; the pull adds a second harmonic.
static void prv_swim(int cycles, float cycle_s, int amplitude, int harmonic, int noise) {
  const int num_samples = cycles * cycle_s * RATE_HZ;
  for (int i = 0; i < num_samples; i++) {
    const float phase = 2 * (float)M_PI * i / (cycle_s * RATE_HZ);
    AccelRawData sample = {
      .x = 200 + amplitude * sinf(phase) + harmonic * sinf(2 * phase + 1) + prv_noise(noise),
      .y = -300 + amplitude / 2 * cosf(phase) + prv_noise(noise),
      .z = -700 + prv_noise(noise),
    };
    s_strokes += stroke_counter_process(&s_counter, &sample, 1);
  }
}

static void prv_rest(int seconds) {
  prv_swim(1, seconds, 0, 0, 40);
}

static void prv_reset(void) {
  s_counter = (StrokeCounter){};
  s_strokes = 0;
  s_noise = 1;
}

PBL_TEST_SETUP(stroke_counter) {
  prv_reset();
}

PBL_TEST(stroke_counter, counts_at_every_pace) {
  const float cycles_s[] = {1.0f, 1.3f, 1.8f, 2.4f, 3.2f, 4.0f};
  for (int i = 0; i < 6; i++) {
    prv_reset();
    prv_rest(5);
    prv_swim(50, cycles_s[i], 900, 0, 60);
    pbl_test_assert_within(s_strokes, 48, 52);
  }
}

PBL_TEST(stroke_counter, counts_uneven_strokes_once) {
  prv_swim(50, 2.0f, 800, 300, 150);
  pbl_test_assert_within(s_strokes, 48, 52);
}

PBL_TEST(stroke_counter, counts_lengths_between_rests) {
  for (int i = 0; i < 4; i++) {
    prv_swim(16, 1.8f, 900, 100, 60);
    prv_rest(20);
  }
  pbl_test_assert_within(s_strokes, 60, 68);
}

PBL_TEST(stroke_counter, ignores_rest_and_gestures) {
  prv_rest(120);
  prv_swim(60, 2.0f, 100, 0, 40);
  for (int i = 0; i < 5; i++) {
    prv_swim(1, 1.5f, 900, 0, 40);
    prv_rest(10);
  }
  pbl_test_assert_eq(s_strokes, 0);
}

PBL_TEST(stroke_counter, ignores_fast_shaking) {
  const float cycles_s[] = {0.2f, 0.3f, 0.4f, 0.45f, 0.5f};
  for (int i = 0; i < 5; i++) {
    prv_reset();
    prv_swim(100, cycles_s[i], 900, 0, 40);
    pbl_test_assert_eq(s_strokes, 0);
  }
}

PBL_TEST(stroke_counter, ignores_zeroed_samples) {
  const AccelRawData zeros[RATE_HZ] = {};
  prv_swim(20, 2.0f, 900, 0, 40);
  const uint32_t strokes = s_strokes;
  for (int i = 0; i < 10; i++) {
    s_strokes += stroke_counter_process(&s_counter, zeros, RATE_HZ);
  }
  pbl_test_assert_eq(s_strokes, strokes);
}

PBL_TEST(stroke_counter, batches_do_not_matter) {
  AccelRawData samples[500];
  for (int i = 0; i < 500; i++) {
    samples[i] = (AccelRawData){.x = 900 * sinf(i / 8.0f), .z = -500};
  }
  StrokeCounter single = {};
  uint32_t strokes = 0;
  for (int i = 0; i < 500; i++) {
    strokes += stroke_counter_process(&single, &samples[i], 1);
  }
  pbl_test_assert_eq(stroke_counter_process(&s_counter, samples, 500), strokes);
  pbl_test_assert(strokes > 5);
}

//! Counts a recorded swim as the watch does, a second of samples at a time
static uint32_t prv_count_recorded_swim(const AccelRawData *(*swim)(int *len)) {
  int len;
  const AccelRawData *samples = swim(&len);
  StrokeCounter counter = {};
  uint32_t strokes = 0;
  for (int i = 0; i < len; i += RATE_HZ) {
    strokes += stroke_counter_process(&counter, &samples[i], PBL_MIN(RATE_HZ, len - i));
  }
  return strokes;
}

// The strokes of the watch arm were counted by the swimmer, within a tenth of them is close enough
PBL_TEST(stroke_counter, counts_recorded_breaststroke) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_breaststroke), 22, 26);
}

PBL_TEST(stroke_counter, counts_recorded_backstroke) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_backstroke), 21, 25);
}

PBL_TEST(stroke_counter, counts_recorded_butterfly) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_butterfly), 24, 28);
}

PBL_TEST(stroke_counter, counts_recorded_freestyle) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_freestyle), 45, 55);
}

// A second session: the swimmer was less sure of these counts
PBL_TEST(stroke_counter, counts_recorded_backstroke_again) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_backstroke_2), 21, 25);
}

PBL_TEST(stroke_counter, counts_recorded_butterfly_again) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_butterfly_2), 26, 33);
}

PBL_TEST(stroke_counter, counts_recorded_freestyle_with_a_shaken_wrist) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_freestyle_shaking), 23, 28);
}

// Drying off and walking away move the arm as much as swimming does, without its rhythm
PBL_TEST(stroke_counter, ignores_recorded_way_out_of_the_pool) {
  pbl_test_assert_within(prv_count_recorded_swim(swim_sample_out_of_the_pool), 0, 2);
}
