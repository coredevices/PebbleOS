/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>

#include <pbl/kernel/compiler.h>

bool process_manager_compiled_with_legacy2_sdk(void);

PBL_WEAK bool graphics_app_uses_original_behaviour(void) {
  return process_manager_compiled_with_legacy2_sdk();
}

typedef struct GBitmap GBitmap;

PBL_WEAK const GBitmap *graphics_app_bitmap(const GBitmap *bitmap, GBitmap *copy) {
  return bitmap;
}
