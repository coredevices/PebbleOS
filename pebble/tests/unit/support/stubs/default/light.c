/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/compiler.h>

void PBL_WEAK light_enable_interaction(void) {
}

void PBL_WEAK light_system_color_request(void) {
}

void PBL_WEAK light_system_color_release(void) {
}

void PBL_WEAK light_set_dark_threshold(uint32_t threshold) {
}

void PBL_WEAK light_ambient_sampling_hold(void) {
}

void PBL_WEAK light_ambient_sampling_release(void) {
}

uint32_t PBL_WEAK light_get_ambient_lux_max(void) {
  return UINT32_MAX;
}
