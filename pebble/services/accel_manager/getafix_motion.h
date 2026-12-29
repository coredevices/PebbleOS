/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

static inline int32_t getafix_motion_threshold_mm_s2(uint8_t percent) {
  // Quantize before converting to mm/s², as on the original ±4 g LIS2DW12.
  // One step is 1/16 g. The sensor driver rounds back to the nearest step.
  const int32_t steps = 28 - percent * 27 / 100;
  return (steps * 196133 + 160) / 320;
}
