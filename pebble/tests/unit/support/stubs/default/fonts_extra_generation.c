/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdatomic.h>

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/resource/system_resource.h>

// As the application's, through what tests override
PBL_WEAK uint32_t fonts_get_extra_fonts_generation(void) {
  return atomic_load_explicit(&g_font_language_generation, memory_order_acquire);
}
