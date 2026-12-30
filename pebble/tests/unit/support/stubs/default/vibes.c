/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>

#include <pbl/kernel/compiler.h>

#include <pebble/applib/ui/vibes.h>
#include <pebble/applib/ui/vibes_private.h>

void PBL_WEAK vibes_long_pulse(void) {
}

void PBL_WEAK vibes_short_pulse(void) {
}

void PBL_WEAK vibes_double_pulse(void) {
}

void PBL_WEAK vibes_cancel(void) {
}

void PBL_WEAK vibes_enqueue_custom_pattern(VibePattern pattern) {
}

void PBL_WEAK vibes_play_effect(VibeEffect effect) {
}

void PBL_WEAK vibes_play_effect_scaled(VibeEffect effect, uint8_t scale) {
}

void PBL_WEAK vibes_hold(uint32_t duration_ms, uint8_t scale) {
}

bool PBL_WEAK sys_touch_haptics_is_enabled(void) {
  return false;
}
