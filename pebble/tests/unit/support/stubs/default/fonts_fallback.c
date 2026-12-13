/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK GFont fonts_get_fallback_font(void) {
  return sys_font_get_system_font(nullptr);
}
