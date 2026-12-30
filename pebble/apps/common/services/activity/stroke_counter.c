/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/util/math.h>

#include <pebble/services/activity/stroke_counter.h>

#define SAMPLE_RATE_HZ 25
#define SCALE          256

// Swings smaller than this aren't strokes
#define MIN_THRESHOLD_MG 150
// 75 cycles of one arm a minute is above any swimmer's rate
#define MIN_CYCLE_SAMPLES (SAMPLE_RATE_HZ * 8 / 10)
// Longer than a glide, the swimmer rests
#define MAX_CYCLE_SAMPLES (SAMPLE_RATE_HZ * 5)
// Cycles that make a rhythm, to leave out turns, push offs and gestures
#define MIN_CYCLES_IN_A_ROW 4
// A cycle this many times longer or shorter than the one before breaks the rhythm: strokes keep
// their pace, drying off or climbing out of the pool don't
#define MAX_CYCLE_CHANGE 2
// An uneven stroke has one fast swing at a time, more are shaking
#define MAX_FAST_SWINGS_IN_A_ROW 1
// About 10 s to settle on the direction the arm swings along
#define DIRECTION_SAMPLES 256

//! The swing of the arm along the direction it moves the most, in 1/256 mG.
//!
//! A stroke moves the watch on all its axes, and which one shows a single swing a cycle depends on
//! the stroke and on how the watch is worn: on the others the pull and the recovery show as two.
//! Following the direction of the largest movement finds the cycle whatever the axes.
static int32_t prv_filter(StrokeCounter *counter, const int32_t raw[3]) {
  int32_t delta[3];
  for (int i = 0; i < 3; i++) {
    const int32_t value = raw[i] * SCALE;
    if (!counter->primed) {
      counter->smooth[i] = value;
      counter->baseline[i] = value;
    }
    // About 1 Hz low pass, and 2.5 s average to remove gravity
    counter->smooth[i] += (value - counter->smooth[i]) / 4;
    counter->baseline[i] += (counter->smooth[i] - counter->baseline[i]) / 64;
    delta[i] = counter->smooth[i] - counter->baseline[i];
  }
  counter->primed = true;

  int64_t along = 0;
  for (int i = 0; i < 3; i++) {
    along += (int64_t)delta[i] * counter->direction[i];
  }
  // Both ways along the direction are the same one: average the swings as if all went one way
  const int32_t sign = along >= 0 ? 1 : -1;
  int64_t length_sq = 0;
  for (int i = 0; i < 3; i++) {
    counter->direction[i] += (sign * delta[i] - counter->direction[i]) / DIRECTION_SAMPLES;
    length_sq += (int64_t)counter->direction[i] * counter->direction[i];
  }
  const int32_t length = integer_sqrt(length_sq);
  const int32_t value = length ? (int32_t)(along / length) : 0;
  counter->swing += (abs(value) - counter->swing) / 64;
  return value;
}

static bool prv_is_cycle(StrokeCounter *counter, int32_t value) {
  const int32_t threshold = PBL_MAX(MIN_THRESHOLD_MG * SCALE, counter->swing * 3 / 4);
  if (value < -threshold) {
    counter->low = true;
  } else if (value > threshold && counter->low) {
    counter->low = false;
    const bool is_fast = counter->samples_since_swing < MIN_CYCLE_SAMPLES;
    counter->samples_since_swing = 0;
    counter->fast_swings_in_a_row =
        is_fast ? PBL_MIN(counter->fast_swings_in_a_row + 1, UINT16_MAX) : 0;
    if (counter->fast_swings_in_a_row > MAX_FAST_SWINGS_IN_A_ROW) {
      counter->cycles_in_a_row = 0;
      counter->samples_since_cycle = 0;
      counter->last_cycle_samples = 0;
      return false;
    }
    return counter->samples_since_cycle >= MIN_CYCLE_SAMPLES;
  }
  return false;
}

uint32_t stroke_counter_process(StrokeCounter *counter, const AccelRawData *samples,
                                uint32_t num_samples) {
  uint32_t strokes = 0;
  for (uint32_t i = 0; i < num_samples; i++) {
    const AccelRawData *sample = &samples[i];
    counter->samples_since_cycle = PBL_MIN(counter->samples_since_cycle + 1, UINT16_MAX);
    counter->samples_since_swing = PBL_MIN(counter->samples_since_swing + 1, UINT16_MAX);
    // Samples are zeroed while the watch vibrates
    if (sample->x == 0 && sample->y == 0 && sample->z == 0) {
      continue;
    }
    const int32_t value = prv_filter(counter, (int32_t[3]){sample->x, sample->y, sample->z});
    if (!prv_is_cycle(counter, value)) {
      continue;
    }
    const uint16_t cycle = counter->samples_since_cycle;
    const uint16_t last = counter->last_cycle_samples;
    if (cycle > MAX_CYCLE_SAMPLES) {
      counter->cycles_in_a_row = 0;
      counter->last_cycle_samples = 0;
    } else {
      if (last && (cycle > last * MAX_CYCLE_CHANGE || last > cycle * MAX_CYCLE_CHANGE)) {
        counter->cycles_in_a_row = 0;
      }
      counter->last_cycle_samples = cycle;
    }
    counter->samples_since_cycle = 0;
    counter->cycles_in_a_row = PBL_MIN(counter->cycles_in_a_row + 1, UINT16_MAX);
    if (counter->cycles_in_a_row == MIN_CYCLES_IN_A_ROW) {
      strokes += MIN_CYCLES_IN_A_ROW;
    } else if (counter->cycles_in_a_row > MIN_CYCLES_IN_A_ROW) {
      strokes++;
    }
  }
  return strokes;
}
