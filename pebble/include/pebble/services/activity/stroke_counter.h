/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/applib/accel_service.h>

/**
 * @file
 * @brief Swimming stroke counter.
 *
 * Counts the full cycles of the arm wearing the watch, from 25 Hz accelerometer samples.
 */

/** @brief Stroke counter state, zero it to start counting. */
typedef struct StrokeCounter {
  /** Smoothed acceleration, in 1/256 mG. */
  int32_t smooth[3];
  /** Slow average of @ref smooth, in 1/256 mG. */
  int32_t baseline[3];
  /** Direction the arm swings along the most, in 1/256 mG. */
  int32_t direction[3];
  /** Average swing along @ref direction, in 1/256 mG. */
  int32_t swing;
  /** Samples since the last arm cycle. */
  uint16_t samples_since_cycle;
  /** Length of the last arm cycle in samples, 0 when there is none to compare with. */
  uint16_t last_cycle_samples;
  //! Samples since the last swing, counted as a cycle or not
  uint16_t samples_since_swing;
  //! Swings in a row too fast to be cycles
  uint16_t fast_swings_in_a_row;
  /** Arm cycles in a row. */
  uint16_t cycles_in_a_row;
  /** The first sample was seen. */
  bool primed;
  /** The arm is in the low half of the cycle. */
  bool low;
} StrokeCounter;

/**
 * @brief Process accelerometer samples.
 *
 * @param counter Counter.
 * @param samples Samples, at 25 Hz.
 * @param num_samples Number of samples.
 * @return Strokes to add to the count.
 */
uint32_t stroke_counter_process(StrokeCounter *counter, const AccelRawData *samples,
                                uint32_t num_samples);
