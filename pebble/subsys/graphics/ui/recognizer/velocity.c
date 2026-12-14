/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "velocity.h"

#include <pbl/kernel/types.h>
#include <pbl/util/units.h>

void recognizer_velocity_record(RecognizerVelocity *velocity, GPoint point, uint64_t ticks) {
  const uint8_t next = (velocity->count == 0)
                           ? 0
                           : (uint8_t)((velocity->head + 1) % RECOGNIZER_VELOCITY_SAMPLE_COUNT);
  velocity->samples[next] = (RecognizerVelocitySample){.point = point, .ticks = ticks};
  velocity->head = next;
  if (velocity->count < RECOGNIZER_VELOCITY_SAMPLE_COUNT) {
    velocity->count++;
  }
}

GPoint recognizer_velocity_compute(const RecognizerVelocity *velocity) {
  if (velocity->count < 2) {
    return GPointZero;
  }
  const uint8_t head = velocity->head;
  const RecognizerVelocitySample *newest = &velocity->samples[head];

  // Walk back from the newest sample to find the oldest sample still inside the window.
  const RecognizerVelocitySample *oldest = newest;
  for (uint8_t i = 1; i < velocity->count; i++) {
    const uint8_t idx =
        (uint8_t)((head + RECOGNIZER_VELOCITY_SAMPLE_COUNT - i) % RECOGNIZER_VELOCITY_SAMPLE_COUNT);
    const RecognizerVelocitySample *candidate = &velocity->samples[idx];
    if (pbl_ticks_to_ms(newest->ticks - candidate->ticks) > RECOGNIZER_VELOCITY_WINDOW_MS) {
      break;
    }
    oldest = candidate;
  }

  const uint32_t dt_ms = pbl_ticks_to_ms(newest->ticks - oldest->ticks);
  if (dt_ms == 0) {
    return GPointZero;
  }
  const int32_t vx =
      ((int32_t)(newest->point.x - oldest->point.x) * PBL_MSEC_PER_SEC) / (int32_t)dt_ms;
  const int32_t vy =
      ((int32_t)(newest->point.y - oldest->point.y) * PBL_MSEC_PER_SEC) / (int32_t)dt_ms;
  return GPoint((int16_t)vx, (int16_t)vy);
}
