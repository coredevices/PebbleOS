/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/applib/graphics/gtypes.h>

// Number of most-recent position samples retained for the velocity estimate.
#define RECOGNIZER_VELOCITY_SAMPLE_COUNT (3)

// Only samples no older than this (relative to the newest sample) contribute to
// the velocity estimate. Value from the reference PT2 touch-nav gesture spec.
#define RECOGNIZER_VELOCITY_WINDOW_MS (100)

typedef struct RecognizerVelocitySample {
  GPoint point;
  uint64_t ticks;
} RecognizerVelocitySample;

// Sample ring buffer; head indexes the newest, filled up to count entries
typedef struct RecognizerVelocity {
  RecognizerVelocitySample samples[RECOGNIZER_VELOCITY_SAMPLE_COUNT];
  uint8_t head;
  uint8_t count;
} RecognizerVelocity;

void recognizer_velocity_record(RecognizerVelocity *velocity, GPoint point, uint64_t ticks);

// Component-wise velocity in px/s over the most-recent samples inside the window,
// (0, 0) when the elapsed time across them is zero.
GPoint recognizer_velocity_compute(const RecognizerVelocity *velocity);
