/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK bool fonts_get_extra_font(uint32_t base_resource_id, uint8_t slot, GFont font) {
  return sys_font_get_language_font(base_resource_id, slot, font);
}
