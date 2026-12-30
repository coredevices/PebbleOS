/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/util/math.h>

#include <pebble/services/activity/stroke_counter.h>

#define SAMPLE_RATE_HZ 25
#define SCALE          256

// Swings smaller than this aren't strokes
#define MIN_THRESHOLD_MG 150
// 100 cycles a minute is above any swimmer's rate
#define MIN_CYCLE_SAMPLES (SAMPLE_RATE_HZ * 6 / 10)
// Longer than a glide, the swimmer rests
#define MAX_CYCLE_SAMPLES (SAMPLE_RATE_HZ * 5)
// Cycles that make a rhythm, to leave out turns, push offs and gestures
#define MIN_CYCLES_IN_A_ROW 3
// An uneven stroke has one fast swing at a time, more are shaking
#define MAX_FAST_SWINGS_IN_A_ROW 1

static void prv_filter(StrokeCounter *counter, const int32_t raw[3]) {
  for (int i = 0; i < 3; i++) {
    const int32_t value = raw[i] * SCALE;
    if (!counter->primed) {
      counter->smooth[i] = value;
      counter->baseline[i] = value;
    }
    // About 1 Hz low pass, and 2.5 s average to remove gravity
    counter->smooth[i] += (value - counter->smooth[i]) / 4;
    counter->baseline[i] += (counter->smooth[i] - counter->baseline[i]) / 64;
    counter->swing[i] += (abs(counter->smooth[i] - counter->baseline[i]) - counter->swing[i]) / 64;
  }
  counter->primed = true;
}

static void prv_select_axis(StrokeCounter *counter) {
  for (int i = 0; i < 3; i++) {
    // Clearly larger, not to jump between two similar axes
    if (counter->swing[i] > counter->swing[counter->axis] * 3 / 2) {
      counter->axis = i;
      counter->low = false;
    }
  }
}

static bool prv_is_cycle(StrokeCounter *counter) {
  const int32_t value = counter->smooth[counter->axis] - counter->baseline[counter->axis];
  const int32_t threshold = PBL_MAX(MIN_THRESHOLD_MG * SCALE, counter->swing[counter->axis] / 2);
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
    prv_filter(counter, (int32_t[3]){sample->x, sample->y, sample->z});
    prv_select_axis(counter);
    if (!prv_is_cycle(counter)) {
      continue;
    }
    if (counter->samples_since_cycle > MAX_CYCLE_SAMPLES) {
      counter->cycles_in_a_row = 0;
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
