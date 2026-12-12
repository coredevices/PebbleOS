/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/platform.h>
#include <pebble/popups/mic_banner.h>

void PBL_WEAK mic_banner_init(void) {
}

void PBL_WEAK mic_banner_show(void) {
}

void PBL_WEAK mic_banner_hide(void) {
}

void PBL_WEAK mic_banner_handle_process_kill(void) {
}

bool PBL_WEAK mic_banner_is_visible(void) {
  return false;
}

int16_t PBL_WEAK mic_banner_get_obstruction_origin_y(void) {
  return PBL_DISPLAY_HEIGHT;
}

bool PBL_WEAK mic_banner_get_accessory_area(GRect *area_out) {
  *area_out = GRectZero;
  return false;
}
