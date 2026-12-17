/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/app.h>
#include <pebble/process_management/process_manager.h>

bool graphics_app_uses_original_behaviour(void) {
  return process_manager_compiled_with_legacy2_sdk();
}

const GBitmap *graphics_app_bitmap(const GBitmap *bitmap, GBitmap *copy) {
  return gbitmap_normalize(bitmap, copy);
}
