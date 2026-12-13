/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/animation/animation_timing.h>

AnimationProgress PBL_WEAK animation_timing_segmented(AnimationProgress time_normalized,
                                                      int32_t index, uint32_t num_segments,
                                                      Fixed_S32_16 duration_fraction) {
  return time_normalized;
}

AnimationProgress PBL_WEAK animation_timing_curve(AnimationProgress time_normalized,
                                                  AnimationCurve curve) {
  return time_normalized;
}

AnimationProgress PBL_WEAK animation_timing_scaled(AnimationProgress time_normalized,
                                                   AnimationProgress interval_start,
                                                   AnimationProgress interval_end) {
  return interval_end;
}
